// MeSidebar.cpp : meZip sidebar: folder tree + image preview

#include "StdAfx.h"

#include <commctrl.h>
#include <shlobj.h>

#include "../../../Common/MyBuffer.h"
#include "../../../Windows/FileFind.h"
#include "../../../Windows/PropVariant.h"

#include "../../PropID.h"

#include "App.h"
#include "MeSidebar.h"
#include "MeUi.h"

#ifdef ZIP7_DARKMODE
#include "../../../../DarkMode/lib/include/Darkmodelib.h"
#endif

using namespace NWindows;

extern HINSTANCE g_hInstance;

static const wchar_t * const kSidebarClass = L"meZipSidebar";
static const wchar_t * const kPreviewClass = L"meZipPreview";
static const UINT_PTR kPreviewTimerID = 1;
static const UINT kPreviewDelayMs = 220;
static const UInt64 kMaxPreviewSize = (UInt64)32 << 20;

static bool g_ClassesRegistered = false;

static void RegisterClasses()
{
  if (g_ClassesRegistered)
    return;
  g_ClassesRegistered = true;
  WNDCLASSW wc;
  memset(&wc, 0, sizeof(wc));
  wc.hInstance = g_hInstance;
  wc.hCursor = ::LoadCursor(NULL, IDC_ARROW);
  wc.lpfnWndProc = CMeSidebar::SidebarProc_Thunk;
  wc.lpszClassName = kSidebarClass;
  ::RegisterClassW(&wc);
  wc.lpfnWndProc = CMeSidebar::PreviewProc_Thunk;
  wc.lpszClassName = kPreviewClass;
  ::RegisterClassW(&wc);
}

// ----------------------------------------------------------------- window procs

LRESULT CALLBACK CMeSidebar::SidebarProc_Thunk(HWND h, UINT m, WPARAM w, LPARAM l)
{
  CMeSidebar *self;
  if (m == WM_NCCREATE)
  {
    self = (CMeSidebar *)((LPCREATESTRUCTW)l)->lpCreateParams;
    ::SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
    self->_wnd = h;
  }
  else
    self = (CMeSidebar *)::GetWindowLongPtrW(h, GWLP_USERDATA);
  if (self)
    return self->OnMessage(m, w, l);
  return ::DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK CMeSidebar::PreviewProc_Thunk(HWND h, UINT m, WPARAM w, LPARAM l)
{
  (void)w;
  if (m == WM_NCCREATE)
    ::SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((LPCREATESTRUCTW)l)->lpCreateParams);
  CMeSidebar *self = (CMeSidebar *)::GetWindowLongPtrW(h, GWLP_USERDATA);
  switch (m)
  {
    case WM_ERASEBKGND:
      return 1;
    case WM_SIZE:
      if (self && self->_bitmap && self->_previewBuf.Size() != 0)
      {
        RECT rc;
        ::GetClientRect(h, &rc);
        const int boxW = (int)(rc.right - 8);
        const int boxH = (int)(rc.bottom - 8);
        if (boxW > 8 && boxH > 8)
        {
          HBITMAP bmp = MeDecodeImageToBox(self->_previewBuf, self->_previewBuf.Size(),
              boxW, boxH, MeGetBackColor(), false);
          if (bmp)
            self->SetPreviewBitmap(bmp);
        }
      }
      return 0;
    case WM_PAINT:
    {
      PAINTSTRUCT ps;
      HDC dc = ::BeginPaint(h, &ps);
      RECT rc;
      ::GetClientRect(h, &rc);
      HBRUSH br = ::CreateSolidBrush(MeGetBackColor());
      ::FillRect(dc, &rc, br);
      ::DeleteObject(br);
      if (self && self->_bitmap)
      {
        BITMAP bm;
        if (::GetObject(self->_bitmap, sizeof(bm), &bm))
        {
          HDC mem = ::CreateCompatibleDC(dc);
          HGDIOBJ old = ::SelectObject(mem, self->_bitmap);
          ::BitBlt(dc, (rc.right - bm.bmWidth) / 2, (rc.bottom - bm.bmHeight) / 2,
              bm.bmWidth, bm.bmHeight, mem, 0, 0, SRCCOPY);
          ::SelectObject(mem, old);
          ::DeleteDC(mem);
        }
      }
      // border: the preview can be docked below or beside the files
#ifdef ZIP7_DARKMODE
      const COLORREF edgeColor = dmlib::isEnabled() ? dmlib::getEdgeColor() : ::GetSysColor(COLOR_3DSHADOW);
#else
      const COLORREF edgeColor = ::GetSysColor(COLOR_3DSHADOW);
#endif
      HPEN pen = ::CreatePen(PS_SOLID, 1, edgeColor);
      HGDIOBJ oldPen = ::SelectObject(dc, pen);
      HBRUSH oldBr = (HBRUSH)::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
      ::Rectangle(dc, rc.left, rc.top, rc.right, rc.bottom);
      ::SelectObject(dc, oldBr);
      ::SelectObject(dc, oldPen);
      ::DeleteObject(pen);
      ::EndPaint(h, &ps);
      return 0;
    }
  }
  return ::DefWindowProcW(h, m, w, l);
}

// ----------------------------------------------------------------- creation

bool CMeSidebar::Create(HWND parent)
{
  RegisterClasses();
  _wnd = NULL;
  HWND w = ::CreateWindowExW(0, kSidebarClass, L"",
      WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
      0, 0, 100, 100, parent, NULL, g_hInstance, this);
  if (!w)
    return false;
  _wnd = w;
  _tree = ::CreateWindowExW(0, L"SysTreeView32", L"",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_SHOWSELALWAYS |
      TVS_HASLINES | TVS_LINESATROOT | TVS_DISABLEDRAGDROP,
      0, 0, 50, 50, _wnd, NULL, g_hInstance, NULL);
  /* The preview is docked below or beside the file panels, so it must be a
     child of the main window, not of the (left) sidebar. */
  _preview = ::CreateWindowExW(0, kPreviewClass, L"",
      WS_CHILD,
      0, 0, 50, 50, parent, NULL, g_hInstance, this);
  if (_tree)
  {
    SHFILEINFOW sfi;
    memset(&sfi, 0, sizeof(sfi));
    HIMAGELIST himl = (HIMAGELIST)::SHGetFileInfoW(L"C:\\", 0, &sfi, sizeof(sfi),
        SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
    if (himl)
      ::SendMessageW(_tree, TVM_SETIMAGELIST, TVSIL_NORMAL, (LPARAM)himl);
    typedef HRESULT (WINAPI *Func_SetWindowTheme)(HWND, LPCWSTR, LPCWSTR);
    HMODULE ux = ::LoadLibraryA("uxtheme.dll");
    if (ux)
    {
      Func_SetWindowTheme f = (Func_SetWindowTheme)(void *)::GetProcAddress(ux, "SetWindowTheme");
      if (f)
        f(_tree, L"Explorer", NULL);
      // we don't free uxtheme.dll: it's already used by common controls
    }
  }
#ifdef ZIP7_DARKMODE
  dmlib::setWindowEraseBgSubclass(_wnd);
  dmlib::setChildCtrlsSubclassAndTheme(_wnd);
#endif
  ApplyTheme();
  return _tree && _preview;
}

void CMeSidebar::Destroy()
{
  _inDestroy = true;
  if (_wnd)
  {
    ::KillTimer(_wnd, kPreviewTimerID);
    ::DestroyWindow(_wnd);
    _wnd = NULL;
    _tree = NULL;
  }
  if (_preview)
  {
    if (::IsWindow(_preview))
      ::DestroyWindow(_preview);
    _preview = NULL;
  }
  if (_bitmap)
  {
    ::DeleteObject(_bitmap);
    _bitmap = NULL;
  }
  _previewBuf.Free();
  _nodes.Clear();
  _rootKey.Empty();
  _inDestroy = false;
}

void CMeSidebar::ApplyTheme()
{
  if (!_tree)
    return;
#ifdef ZIP7_DARKMODE
  if (dmlib::isEnabled())
  {
    ::SendMessageW(_tree, TVM_SETBKCOLOR, 0, (LPARAM)MeGetBackColor());
    ::SendMessageW(_tree, TVM_SETTEXTCOLOR, 0, (LPARAM)MeGetTextColor());
    ::SendMessageW(_tree, TVM_SETLINECOLOR, 0, (LPARAM)dmlib::getEdgeColor());
  }
  else
#endif
  {
    ::SendMessageW(_tree, TVM_SETBKCOLOR, 0, (LPARAM)-1);
    ::SendMessageW(_tree, TVM_SETTEXTCOLOR, 0, (LPARAM)-1);
    ::SendMessageW(_tree, TVM_SETLINECOLOR, 0, (LPARAM)-1);
  }
  if (_preview)
    ::InvalidateRect(_preview, NULL, TRUE);
}

void CMeSidebar::Move(int x, int y, int w, int h)
{
  if (_wnd)
    ::MoveWindow(_wnd, x, y, w, h, TRUE);
}

void CMeSidebar::Show(bool show)
{
  if (_wnd)
    ::ShowWindow(_wnd, show ? SW_SHOW : SW_HIDE);
}

void CMeSidebar::MovePreview(int x, int y, int w, int h)
{
  if (_preview)
    ::MoveWindow(_preview, x, y, w, h, TRUE);
}

void CMeSidebar::ShowPreview(bool show)
{
  if (_preview)
    ::ShowWindow(_preview, show ? SW_SHOW : SW_HIDE);
}

void CMeSidebar::SetPreviewInSidebar(bool inSidebar)
{
  _previewInSidebar = inSidebar;
  _sidebarPreviewHeight = 0;
  if (_wnd && _preview && ::IsWindow(_preview))
  {
    const HWND newParent = inSidebar ? _wnd : ::GetParent(_wnd);
    if (::GetParent(_preview) != newParent)
      ::SetParent(_preview, newParent);
  }
  Layout();
}

void CMeSidebar::LayoutSidebarPreview(int height)
{
  if (!_previewInSidebar)
    return;
  _sidebarPreviewHeight = height;
  Layout();
}

void CMeSidebar::Layout()
{
  if (!_wnd || !_tree)
    return;
  RECT rc;
  ::GetClientRect(_wnd, &rc);
  int ph = 0;
  if (_previewInSidebar && _sidebarPreviewHeight > 0)
    ph = MyMin(_sidebarPreviewHeight, (int)(rc.bottom - 80));
  if (ph < 0)
    ph = 0;
  ::MoveWindow(_tree, 0, 0, rc.right, rc.bottom - ph, TRUE);
  if (_previewInSidebar && ph > 0 && _preview && ::IsWindow(_preview))
    ::MoveWindow(_preview, 0, rc.bottom - ph, rc.right, ph, TRUE);
}

// ----------------------------------------------------------------- tree

int CMeSidebar::GetSysIconIndex(const UString &path, DWORD attrib)
{
  SHFILEINFOW sfi;
  memset(&sfi, 0, sizeof(sfi));
  UINT flags = SHGFI_SYSICONINDEX | SHGFI_SMALLICON;
  if (attrib != 0)
    flags |= SHGFI_USEFILEATTRIBUTES;
  if (!::SHGetFileInfoW(path, attrib, &sfi, sizeof(sfi), flags))
    return 0;
  return sfi.iIcon;
}

void CMeSidebar::ClearTree()
{
  _syncing = true;
  ::SendMessageW(_tree, TVM_DELETEITEM, 0, (LPARAM)TVI_ROOT);
  _syncing = false;
  _nodes.Clear();
}

HTREEITEM CMeSidebar::AddNode(HTREEITEM parent, CMeTreeNode &node, int image)
{
  const LPARAM index = (LPARAM)_nodes.Size();
  _nodes.Add(node);
  TVINSERTSTRUCTW tvi;
  memset(&tvi, 0, sizeof(tvi));
  tvi.hParent = parent;
  tvi.hInsertAfter = TVI_LAST;
  tvi.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_CHILDREN;
  tvi.item.pszText = (LPWSTR)(LPCWSTR)node.Name;
  tvi.item.lParam = index;
  tvi.item.iImage = image;
  tvi.item.iSelectedImage = image;
  tvi.item.cChildren = 1;
  return (HTREEITEM)::SendMessageW(_tree, TVM_INSERTITEMW, 0, (LPARAM)&tvi);
}

void CMeSidebar::BuildFsRoot()
{
  ClearTree();
  _rootKey = L"?FS";
  wchar_t buf[512];
  const DWORD len = ::GetLogicalDriveStringsW((DWORD)Z7_ARRAY_SIZE(buf) - 1, buf);
  if (len == 0 || len >= Z7_ARRAY_SIZE(buf))
    return;
  for (const wchar_t *p = buf; *p != 0; p += wcslen(p) + 1)
  {
    CMeTreeNode node;
    node.Path = p;
    SHFILEINFOW sfi;
    memset(&sfi, 0, sizeof(sfi));
    ::SHGetFileInfoW(p, 0, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_DISPLAYNAME);
    node.Name = sfi.szDisplayName[0] ? UString(sfi.szDisplayName) : UString(p);
    AddNode(TVI_ROOT, node, sfi.iIcon);
  }
}

void CMeSidebar::BuildArcRoot(const UString &archivePrefix, IFolderFolder *root, const UString &name)
{
  ClearTree();
  _rootKey = archivePrefix;
  CMeTreeNode node;
  node.Name = name;
  node.Path = archivePrefix;
  node.Folder = root;
  node.IsArc = true;
  const HTREEITEM item = AddNode(TVI_ROOT, node, GetSysIconIndex(name, FILE_ATTRIBUTE_ARCHIVE));
  (void)item;
}

void CMeSidebar::Populate(HTREEITEM item)
{
  TVITEMW tv;
  memset(&tv, 0, sizeof(tv));
  tv.mask = TVIF_PARAM;
  tv.hItem = item;
  if (!::SendMessageW(_tree, TVM_GETITEMW, 0, (LPARAM)&tv))
    return;
  const unsigned nodeIndex = (unsigned)tv.lParam;
  if (nodeIndex >= _nodes.Size() || _nodes[nodeIndex].Loaded)
    return;
  _nodes[nodeIndex].Loaded = true;
  const CMeTreeNode parentNode = _nodes[nodeIndex];

  struct CChild { UString Name; CMyComPtr<IFolderFolder> Folder; };
  CObjectVector<CChild> children;

  if (parentNode.IsArc)
  {
    IFolderFolder *folder = parentNode.Folder;
    if (folder && folder->LoadItems() == S_OK)
    {
      UInt32 num = 0;
      folder->GetNumberOfItems(&num);
      for (UInt32 i = 0; i < num; i++)
      {
        NCOM::CPropVariant prop;
        if (folder->GetProperty(i, kpidIsDir, &prop) != S_OK ||
            prop.vt != VT_BOOL || prop.boolVal == VARIANT_FALSE)
          continue;
        NCOM::CPropVariant nameProp;
        if (folder->GetProperty(i, kpidName, &nameProp) != S_OK || nameProp.vt != VT_BSTR)
          continue;
        CChild &c = children.AddNew();
        c.Name = nameProp.bstrVal;
        folder->BindToFolder(i, &c.Folder);
      }
    }
  }
  else
  {
    NFile::NFind::CEnumerator enumerator;
    enumerator.SetDirPrefix(us2fs(parentNode.Path));
    NFile::NFind::CFileInfo fi;
    while (enumerator.Next(fi))
    {
      if (!fi.IsDir())
        continue;
      if (fi.Attrib & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))
        continue;
      CChild &c = children.AddNew();
      c.Name = fs2us(fi.Name);
    }
  }

  const int folderIcon = GetSysIconIndex(L"folder", FILE_ATTRIBUTE_DIRECTORY);
  FOR_VECTOR (i, children)
  {
    CMeTreeNode node;
    node.Name = children[i].Name;
    node.Path = parentNode.Path + children[i].Name;
    node.Path.Add_PathSepar();
    node.IsArc = parentNode.IsArc;
    node.Folder = children[i].Folder;
    AddNode(item, node, folderIcon);
  }
  if (children.IsEmpty())
  {
    TVITEMW t2;
    memset(&t2, 0, sizeof(t2));
    t2.mask = TVIF_CHILDREN;
    t2.hItem = item;
    t2.cChildren = 0;
    ::SendMessageW(_tree, TVM_SETITEMW, 0, (LPARAM)&t2);
  }
  else
  {
    ::SendMessageW(_tree, TVM_SORTCHILDREN, 0, (LPARAM)item);
  }
}

HTREEITEM CMeSidebar::FindChild(HTREEITEM parent, const UString &name)
{
  HTREEITEM child = (HTREEITEM)::SendMessageW(_tree, TVM_GETNEXTITEM,
      TVGN_CHILD, (LPARAM)parent);
  while (child)
  {
    wchar_t text[MAX_PATH + 1];
    TVITEMW tv;
    memset(&tv, 0, sizeof(tv));
    tv.mask = TVIF_TEXT;
    tv.hItem = child;
    tv.pszText = text;
    tv.cchTextMax = MAX_PATH;
    if (::SendMessageW(_tree, TVM_GETITEMW, 0, (LPARAM)&tv))
      if (name.IsEqualTo_NoCase(text))
        return child;
    child = (HTREEITEM)::SendMessageW(_tree, TVM_GETNEXTITEM, TVGN_NEXT, (LPARAM)child);
  }
  return NULL;
}

static void SplitPath(const UString &s, UStringVector &parts)
{
  parts.Clear();
  UString cur;
  for (unsigned i = 0; i < s.Len(); i++)
  {
    const wchar_t c = s[i];
    if (c == L'\\' || c == L'/')
    {
      if (!cur.IsEmpty())
        parts.Add(cur);
      cur.Empty();
    }
    else
      cur += c;
  }
  if (!cur.IsEmpty())
    parts.Add(cur);
}

void CMeSidebar::SyncTree()
{
  if (!_tree || _inDestroy)
    return;
  CPanel &panel = g_App.GetFocusedPanel();
  if (!panel._folder)
    return;

  const UString prefix = panel._currentFolderPrefix;
  UStringVector parts;
  HTREEITEM cur = NULL;

  if (panel._parentFolders.IsEmpty())
  {
    if (_rootKey != L"?FS")
      BuildFsRoot();
    if (!panel.IsFSFolder() || prefix.Len() < 2 || prefix[1] != L':')
      return;
    SplitPath(prefix, parts);
    if (parts.IsEmpty())
      return;
    UString drive = parts[0];
    drive.Add_PathSepar();
    HTREEITEM item = (HTREEITEM)::SendMessageW(_tree, TVM_GETNEXTITEM, TVGN_ROOT, 0);
    while (item)
    {
      TVITEMW tv;
      memset(&tv, 0, sizeof(tv));
      tv.mask = TVIF_PARAM;
      tv.hItem = item;
      if (::SendMessageW(_tree, TVM_GETITEMW, 0, (LPARAM)&tv) &&
          (unsigned)tv.lParam < _nodes.Size() && _nodes[(unsigned)tv.lParam].Path.IsEqualTo_NoCase(drive))
        break;
      item = (HTREEITEM)::SendMessageW(_tree, TVM_GETNEXTITEM, TVGN_NEXT, (LPARAM)item);
    }
    cur = item;
    parts.DeleteFrontal(1);
  }
  else
  {
    const UString inner = GetFolderPath(panel._folder);
    if (inner.Len() > prefix.Len())
      return;
    const UString archivePrefix = prefix.Left(prefix.Len() - inner.Len());
    if (_rootKey != archivePrefix)
    {
      CMyComPtr<IFolderFolder> folder = panel._folder;
      for (unsigned guard = 0; guard < 1000; guard++)
      {
        CMyComPtr<IFolderFolder> up;
        if (folder->BindToParentFolder(&up) != S_OK || !up)
          break;
        folder = up;
      }
      BuildArcRoot(archivePrefix, folder, panel._parentFolders.Back().RelPath);
    }
    cur = (HTREEITEM)::SendMessageW(_tree, TVM_GETNEXTITEM, TVGN_ROOT, 0);
    SplitPath(inner, parts);
  }

  if (!cur)
    return;
  for (unsigned i = 0; i < parts.Size(); i++)
  {
    Populate(cur);
    ::SendMessageW(_tree, TVM_EXPAND, TVE_EXPAND, (LPARAM)cur);
    HTREEITEM next = FindChild(cur, parts[i]);
    if (!next)
      break;
    cur = next;
  }
  _syncing = true;
  ::SendMessageW(_tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)cur);
  ::SendMessageW(_tree, TVM_ENSUREVISIBLE, 0, (LPARAM)cur);
  _syncing = false;
  OnItemChanged();
}

// ----------------------------------------------------------------- preview

void CMeSidebar::SetPreviewBitmap(HBITMAP bmp)
{
  if (_bitmap)
    ::DeleteObject(_bitmap);
  _bitmap = bmp;
  if (_preview)
    ::InvalidateRect(_preview, NULL, TRUE);
}

void CMeSidebar::OnItemChanged()
{
  if (_wnd && !_inDestroy)
    ::SetTimer(_wnd, kPreviewTimerID, kPreviewDelayMs, NULL);
}

void CMeSidebar::UpdatePreview()
{
  if (!_preview)
    return;
  CPanel &panel = g_App.GetFocusedPanel();
  HBITMAP bmp = NULL;
  _previewBuf.Free();
  const int index = panel._folder ? panel._listView.GetFocusedItem() : -1;
  if (index >= 0)
  {
    const unsigned real = panel.GetRealItemIndex(index);
    if (real != kParentIndex && !panel.IsItem_Folder(real) &&
        MeIsImageFileName(panel.GetItemName(real)))
    {
      CByteBuffer buf;
      if (panel.MeGetItemImageData(real, kMaxPreviewSize, buf))
      {
        RECT rc;
        ::GetClientRect(_preview, &rc);
        const int boxW = MyMax((int)(rc.right - 8), 120);
        const int boxH = MyMax((int)(rc.bottom - 8), 120);
        bmp = MeDecodeImageToBox(buf, buf.Size(), boxW, boxH, MeGetBackColor(), false);
        if (bmp)
          _previewBuf = buf; // keep data to re-render after resize
      }
    }
  }
  SetPreviewBitmap(bmp);
}

// ----------------------------------------------------------------- messages

LRESULT CMeSidebar::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  switch (message)
  {
    case WM_SIZE:
      Layout();
      return 0;
    case WM_ERASEBKGND:
    {
      RECT rc;
      ::GetClientRect(_wnd, &rc);
      HBRUSH br = ::CreateSolidBrush(MeGetBackColor());
      ::FillRect((HDC)wParam, &rc, br);
      ::DeleteObject(br);
      return 1;
    }
    case WM_TIMER:
      if (wParam == kPreviewTimerID)
      {
        ::KillTimer(_wnd, kPreviewTimerID);
        UpdatePreview();
        // the preview window may have appeared / disappeared: re-layout panels
        g_App.MoveSubWindows();
        return 0;
      }
      break;
    case WM_NOTIFY:
    {
      LPNMHDR hdr = (LPNMHDR)lParam;
      if (hdr->hwndFrom != _tree)
        break;
      if (hdr->code == NM_CUSTOMDRAW)
      {
#ifdef ZIP7_DARKMODE
        if (dmlib::isEnabled())
        {
          LPNMTVCUSTOMDRAW cd = (LPNMTVCUSTOMDRAW)lParam;
          if (cd->nmcd.dwDrawStage == CDDS_PREPAINT)
            return CDRF_NOTIFYITEMDRAW;
          if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT
              && (cd->nmcd.uItemState & CDIS_SELECTED) != 0)
          {
            const COLORREF hi = dmlib::getHighlightColor();
            cd->clrTextBk = hi;
            cd->clrText = dmlib::isColorDark(hi) ? RGB(0xFF, 0xFF, 0xFF) : RGB(0, 0, 0);
            return CDRF_NEWFONT;
          }
        }
#endif
        return 0;
      }
      if (hdr->code == TVN_ITEMEXPANDINGW || hdr->code == TVN_ITEMEXPANDINGA)
      {
        LPNMTREEVIEWW nm = (LPNMTREEVIEWW)lParam;
        if (nm->action == TVE_EXPAND)
          Populate(nm->itemNew.hItem);
        return 0;
      }
      if (hdr->code == TVN_SELCHANGEDW || hdr->code == TVN_SELCHANGEDA)
      {
        if (_syncing)
          return 0;
        LPNMTREEVIEWW nm = (LPNMTREEVIEWW)lParam;
        const unsigned idx = (unsigned)nm->itemNew.lParam;
        if (idx < _nodes.Size())
        {
          const UString path = _nodes[idx].Path;
          CPanel &panel = g_App.GetFocusedPanel();
          if (path != panel._currentFolderPrefix)
          {
            CPanel::CDisableTimerProcessing disableTimerProcessing(panel);
            panel.BindToPathAndRefresh(path);
          }
        }
        return 0;
      }
      break;
    }
  }
  return ::DefWindowProcW(_wnd, message, wParam, lParam);
}
