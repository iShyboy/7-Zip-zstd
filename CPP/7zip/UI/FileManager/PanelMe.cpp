// PanelMe.cpp : meZip additions to CPanel
//   toolbar actions, in-memory image access, thumbnail view

#include "StdAfx.h"

#include <commdlg.h>

#include "../../../Windows/FileFind.h"
#include "../../../Windows/FileIO.h"
#include "../../../Windows/FileName.h"
#include "../../../Windows/PropVariant.h"

#include "../../PropID.h"

#include "../Common/ArchiveName.h"
#include "../Common/CompressCall.h"
#include "../Common/ZipRegistry.h"

#include "resource.h"

#include "ExtractCallback.h"
#include "LangUtils.h"
#include "MeUi.h"
#include "Panel.h"
#include "FormatUtils.h"

using namespace NWindows;
using namespace NFile;

extern UInt32 g_FmArcCodePage; // Agent.cpp
extern HINSTANCE g_hInstance;

// function from ContextMenu.cpp
UString GetSubFolderNameForExtract(const UString &arcPath);

static const int kMeThumbW = 132;
static const int kMeThumbH = 92;
static const unsigned kMeMaxThumbs = 400;
static const UInt64 kMeMaxThumbFileSize = (UInt64)8 << 20;
static const UInt64 kMeMaxThumbBatchSize = (UInt64)300 << 20;

#define kMeTempPrefix FTEXT("7zP")

// ---------------------------------------------------------------- toolbar actions

UString CPanel::MeGetTopArchivePath() const
{
  if (_parentFolders.IsEmpty())
    return UString();
  const CFolderLink &fl = _parentFolders.Front();
  if (fl.IsVirtual)
    return UString();
  return fl.ParentFolderPath + fl.RelPath;
}

void CPanel::MeOpenArchiveDialog()
{
  wchar_t buf[MAX_PATH * 2];
  buf[0] = 0;
  OPENFILENAMEW ofn;
  memset(&ofn, 0, sizeof(ofn));
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = GetParent();
  ofn.lpstrFilter = L"All files\0*.*\0";
  ofn.lpstrFile = buf;
  ofn.nMaxFile = (DWORD)Z7_ARRAY_SIZE(buf);
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER;
  const UString initDir = Is_IO_FS_Folder() ? GetFsPath() : UString();
  if (!initDir.IsEmpty())
    ofn.lpstrInitialDir = initDir;
  if (!::GetOpenFileNameW(&ofn))
    return;
  BindToPathAndRefresh(UString(buf));
  SetFocusToList();
}

void CPanel::MeNewArchiveDialog()
{
  // we ask files and then create new archive from them
  const unsigned kBufSize = 1 << 16;
  wchar_t *buf = new wchar_t[kBufSize];
  buf[0] = 0;
  OPENFILENAMEW ofn;
  memset(&ofn, 0, sizeof(ofn));
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = GetParent();
  ofn.lpstrFilter = L"All files\0*.*\0";
  ofn.lpstrFile = buf;
  ofn.nMaxFile = kBufSize;
  ofn.lpstrTitle = L"New archive: select files to add";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY |
      OFN_EXPLORER | OFN_ALLOWMULTISELECT;
  const UString initDir = Is_IO_FS_Folder() ? GetFsPath() : UString();
  if (!initDir.IsEmpty())
    ofn.lpstrInitialDir = initDir;

  UStringVector names;
  UString destDir;
  if (::GetOpenFileNameW(&ofn))
  {
    const wchar_t *p = buf;
    const UString first(p);
    p += first.Len() + 1;
    if (*p == 0)
    {
      // single file
      names.Add(first);
      const int pos = first.ReverseFind_PathSepar();
      if (pos >= 0)
        destDir = first.Left((unsigned)pos + 1);
    }
    else
    {
      destDir = first;
      destDir.Add_PathSepar();
      while (*p != 0)
      {
        const UString s(p);
        names.Add(destDir + s);
        p += s.Len() + 1;
      }
    }
  }
  delete []buf;
  if (names.IsEmpty())
    return;
  UString baseName;
  const UString arcName = CreateArchiveName(names,
      false, // isHash
      NULL,  // CFileInfo *fi
      baseName);
  CompressFiles(destDir, arcName, L"",
      true,   // addExtension
      names,
      false,  // email
      true,   // showDialog
      false); // waitFinish
}

void CPanel::MeExtractQuick(bool toSubFolder)
{
  UStringVector paths;
  UString outFolder;
  const UString topArc = MeGetTopArchivePath();
  if (!topArc.IsEmpty())
  {
    paths.Add(topArc);
    const int pos = topArc.ReverseFind_PathSepar();
    outFolder = topArc.Left((unsigned)(pos + 1));
    if (toSubFolder)
      outFolder += GetSubFolderNameForExtract(topArc.Ptr((unsigned)(pos + 1)));
  }
  else
  {
    if (!_parentFolders.IsEmpty() || !Is_IO_FS_Folder())
    {
      ExtractArchives();
      return;
    }
    CRecordVector<UInt32> indices;
    Get_ItemIndices_Operated(indices);
    if (indices.IsEmpty() || FindDir_InOperatedList(indices) != -1)
    {
      MessageBox_Error_LangID(IDS_SELECT_FILES);
      return;
    }
    GetFilePaths(indices, paths);
    outFolder = GetFsPath();
    if (toSubFolder)
      outFolder.Add_Char('*');
  }
  if (toSubFolder && !topArc.IsEmpty())
    outFolder.Add_PathSepar();
  else if (toSubFolder)
    outFolder.Add_PathSepar();

  CContextMenuInfo ci;
  ci.Load();
  ::ExtractArchives(paths, outFolder,
      false  // showDialog
      , false  // elimDup
      , ci.WriteZone);
}

void CPanel::MeSetArcCodePage(UInt32 codePage)
{
  g_FmArcCodePage = codePage;
  if (_parentFolders.IsEmpty())
    return;
  LoadFullPath();
  const UString prefix = _currentFolderPrefix;
  CDisableTimerProcessing disableTimerProcessing(*this);
  CloseOpenFolders();
  BindToPathAndRefresh(prefix);
  SetFocusToList();
}

// ---------------------------------------------------------------- image data

bool CPanel::MeGetItemImageData(unsigned index, UInt64 maxSize, CByteBuffer &buf)
{
  buf.Free();
  if (index == kParentIndex || !_folder)
    return false;
  if (IsItem_Folder(index))
    return false;
  const UInt64 size = GetItemSize(index);
  if (size == 0 || size > maxSize || size == (UInt64)(Int64)-1)
    return false;

  if (IsFSFolder() && _parentFolders.IsEmpty())
  {
    const UString path = GetFsPath() + GetItemRelPath(index);
    NIO::CInFile file;
    if (!file.Open(us2fs(path)))
      return false;
    buf.Alloc((size_t)size);
    size_t processed = 0;
    if (!file.ReadFull(buf, (size_t)size, processed) || processed != (size_t)size)
    {
      buf.Free();
      return false;
    }
    return true;
  }

  if (_parentFolders.IsEmpty() || !_folderOperations)
    return false;

  {
    NCOM::CPropVariant prop;
    if (_folder->GetProperty(index, kpidEncrypted, &prop) == S_OK)
      if (prop.vt == VT_BOOL && prop.boolVal != VARIANT_FALSE)
        return false;
  }

  NDir::CTempDir tempDir;
  if (!tempDir.Create(kMeTempPrefix))
    return false;
  FString tempDirNorm = tempDir.GetPath();
  NName::NormalizeDirPathPrefix(tempDirNorm);

  CVirtFileSystem *virtSpec = new CVirtFileSystem;
  CMyComPtr<ISequentialOutStream> virtFs = virtSpec;
  virtSpec->FileName = GetItemName(index);
  virtSpec->IsAltStreamFile = false;
  virtSpec->MaxTotalAllocSize = (size_t)size + (1 << 16);
  virtSpec->DirPrefix = tempDirNorm;

  CCopyToOptions options;
  options.streamMode = true;
  options.includeAltStreams = false;
  options.replaceAltStreamChars = false;
  options.silent = true;
  options.NeedRegistryZone = false;
  options.ZoneIdMode = NExtract::NZoneIdMode::kNone;
  options.VirtFileSystemSpec = virtSpec;
  options.folder = fs2us(tempDirNorm);
  options.showErrorMessages = false;

  CRecordVector<UInt32> indices;
  indices.Add(index);
  UStringVector messages;
  bool usePassword = false;
  UString password;
  {
    const CFolderLink &fl = _parentFolders.Back();
    usePassword = fl.UsePassword;
    password = fl.Password;
  }
  const HRESULT res = CopyTo(options, indices, &messages, usePassword, password);
  if (res != S_OK || !messages.IsEmpty() || virtSpec->WasStreamFlushedToFS())
    return false;
  int idx = virtSpec->Index_of_MainExtractedFile_in_Files;
  if (idx < 0)
  {
    if (virtSpec->Files.Size() != 1)
      return false;
    idx = 0;
  }
  const CVirtFile &file = virtSpec->Files[(unsigned)idx];
  buf.CopyFrom(file.Data, file.WrittenSize);
  return buf.Size() != 0;
}

// ---------------------------------------------------------------- thumbnails

static COLORREF Me_GetListBack()
{
  return MeGetBackColor();
}

int CPanel::MeAddTile(HBITMAP bmp)
{
  if (!bmp || !(HIMAGELIST)_meThumbList)
    return -1;
  return ImageList_Add(_meThumbList, bmp, NULL);
}

static HBITMAP Me_MakeIconTile(HICON icon, int w, int h, COLORREF back)
{
  HDC sdc = ::GetDC(NULL);
  HDC dc = ::CreateCompatibleDC(sdc);
  HBITMAP bmp = ::CreateCompatibleBitmap(sdc, w, h);
  HGDIOBJ old = ::SelectObject(dc, bmp);
  RECT rc = { 0, 0, w, h };
  HBRUSH br = ::CreateSolidBrush(back);
  ::FillRect(dc, &rc, br);
  ::DeleteObject(br);
  if (icon)
  {
    const int cx = ::GetSystemMetrics(SM_CXICON);
    const int cy = ::GetSystemMetrics(SM_CYICON);
    ::DrawIconEx(dc, (w - cx) / 2, (h - cy) / 2, icon, cx, cy, 0, NULL, DI_NORMAL);
  }
  ::SelectObject(dc, old);
  ::DeleteDC(dc);
  ::ReleaseDC(NULL, sdc);
  return bmp;
}

static HICON Me_GetShellIcon(const wchar_t *name, DWORD attrib)
{
  SHFILEINFOW sfi;
  memset(&sfi, 0, sizeof(sfi));
  if (!::SHGetFileInfoW(name, attrib, &sfi, sizeof(sfi),
      SHGFI_USEFILEATTRIBUTES | SHGFI_ICON | SHGFI_LARGEICON))
    return NULL;
  return sfi.hIcon;
}

void CPanel::MeThumbs_ResetList()
{
  _meThumbNames.Clear();
  _meThumbImg.Clear();
  _meThumbExt.Clear();
  _meThumbExtImg.Clear();
  const HIMAGELIST old = (HIMAGELIST)_meThumbList;
  _meThumbList.Detach();
  _meThumbList.Create(kMeThumbW, kMeThumbH, ILC_COLOR32, 0, 64);
  const COLORREF back = Me_GetListBack();
  {
    HICON icon = Me_GetShellIcon(L"folder", FILE_ATTRIBUTE_DIRECTORY);
    HBITMAP bmp = Me_MakeIconTile(icon, kMeThumbW, kMeThumbH, back);
    _meFolderImg = MeAddTile(bmp);
    ::DeleteObject(bmp);
    if (icon) ::DestroyIcon(icon);
  }
  {
    HICON icon = Me_GetShellIcon(L"file", FILE_ATTRIBUTE_NORMAL);
    HBITMAP bmp = Me_MakeIconTile(icon, kMeThumbW, kMeThumbH, back);
    _meFileImg = MeAddTile(bmp);
    ::DeleteObject(bmp);
    if (icon) ::DestroyIcon(icon);
  }
  if (_listView)
  {
    _listView.SetImageList(_meThumbList, LVSIL_NORMAL);
    ListView_SetIconSpacing((HWND)_listView, kMeThumbW + 28, kMeThumbH + 44);
  }
  if (old)
    ImageList_Destroy(old);
}

void CPanel::MeThumbs_Stop()
{
  if ((HWND)*this)
    KillTimer(kMeThumbTimerID);
  _meThumbPending.Clear();
  _meThumbNeedExtract = false;
  _meThumbTemp.Remove();
}

void CPanel::MeSetThumbMode(bool on)
{
  if (on == _meThumbActive)
    return;
  if (on)
  {
    _meThumbActive = true;
    _meThumbPrefix.Empty();
    MeThumbs_ResetList();
  }
  else
  {
    _meThumbActive = false;
    MeThumbs_Stop();
    if (_listView)
    {
      _listView.SetImageList(Shell_Get_SysImageList_smallIcons(false), LVSIL_NORMAL);
      ListView_SetIconSpacing((HWND)_listView, -1, -1);
    }
    const HIMAGELIST old = _meThumbList.Detach();
    if (old)
      ImageList_Destroy(old);
  }
}

void CPanel::MeSetItemImage(int listIndex, int image)
{
  LVITEMW it;
  memset(&it, 0, sizeof(it));
  it.mask = LVIF_IMAGE;
  it.iItem = listIndex;
  it.iImage = image;
  ::SendMessageW((HWND)_listView, LVM_SETITEMW, 0, (LPARAM)&it);
}

int CPanel::MeTypeTile(const UString &name)
{
  const int dot = name.ReverseFind_Dot();
  if (dot < 0)
    return _meFileImg;
  UString ext = name.Ptr((unsigned)dot);
  ext.MakeLower_Ascii();
  FOR_VECTOR (i, _meThumbExt)
    if (_meThumbExt[i] == ext)
      return _meThumbExtImg[i];
  int img = _meFileImg;
  HICON icon = Me_GetShellIcon(UString(L"file") + ext, FILE_ATTRIBUTE_NORMAL);
  if (icon)
  {
    HBITMAP bmp = Me_MakeIconTile(icon, kMeThumbW, kMeThumbH, Me_GetListBack());
    img = MeAddTile(bmp);
    ::DeleteObject(bmp);
    ::DestroyIcon(icon);
    if (img < 0)
      img = _meFileImg;
  }
  _meThumbExt.Add(ext);
  _meThumbExtImg.Add(img);
  return img;
}

void CPanel::MeAfterRefresh()
{
  if (!_meThumbActive || !_folder)
    return;
  if (_currentFolderPrefix != _meThumbPrefix)
  {
    MeThumbs_Stop();
    _meThumbPrefix = _currentFolderPrefix;
    MeThumbs_ResetList();
  }
  _meThumbPending.Clear();
  _meThumbTemp.Remove();

  const int n = _listView.GetItemCount();
  const int top = n > 0 ? ListView_GetTopIndex((HWND)_listView) : 0;
  unsigned numImages = 0;
  CRecordVector<UInt32> pendingByList;
  for (int k = 0; k < n; k++)
  {
    // visual order starting from the first visible item
    const int i = (top + k) % n;
    const unsigned real = GetRealItemIndex(i);
    int img = _meFolderImg;
    if (real != kParentIndex && !(real < _isDirVector.Size() && _isDirVector[real]))
    {
      const UString name = GetItemName(real);
      if (MeIsImageFileName(name) && numImages < kMeMaxThumbs)
      {
        numImages++;
        img = -1;
        FOR_VECTOR (c, _meThumbNames)
          if (_meThumbNames[c] == name)
          {
            img = _meThumbImg[c];
            break;
          }
        if (img < 0)
        {
          img = MeTypeTile(name);
          _meThumbPending.Add(real);
        }
      }
      else
        img = MeTypeTile(name);
    }
    MeSetItemImage(i, img);
  }
  if (!_meThumbPending.IsEmpty())
  {
    _meThumbNeedExtract = !IsFSFolder() || !_parentFolders.IsEmpty();
    SetTimer(kMeThumbTimerID, 60);
  }
}

void CPanel::MeThumbs_ExtractBatch()
{
  // extracts all pending image files of archive folder to temp directory in one pass
  if (_meThumbPending.IsEmpty() || _parentFolders.IsEmpty() || !_folderOperations)
  {
    _meThumbPending.Clear();
    return;
  }
  CRecordVector<UInt32> indices;
  UInt64 total = 0;
  FOR_VECTOR (i, _meThumbPending)
  {
    const UInt32 real = _meThumbPending[i];
    const UInt64 size = GetItemSize(real);
    if (size == 0 || size > kMeMaxThumbFileSize || size == (UInt64)(Int64)-1)
      continue;
    NCOM::CPropVariant prop;
    if (_folder->GetProperty(real, kpidEncrypted, &prop) == S_OK)
      if (prop.vt == VT_BOOL && prop.boolVal != VARIANT_FALSE)
        continue;
    if (total + size > kMeMaxThumbBatchSize)
      break;
    total += size;
    indices.Add(real);
  }
  _meThumbPending = indices;
  if (indices.IsEmpty())
    return;
  if (!_meThumbTemp.Create(kMeTempPrefix))
  {
    _meThumbPending.Clear();
    return;
  }
  _meThumbTempDir = _meThumbTemp.GetPath();
  NName::NormalizeDirPathPrefix(_meThumbTempDir);

  CCopyToOptions options;
  options.includeAltStreams = false;
  options.silent = true;
  options.NeedRegistryZone = false;
  options.ZoneIdMode = NExtract::NZoneIdMode::kNone;
  options.folder = fs2us(_meThumbTempDir);
  options.showErrorMessages = false;
  UStringVector messages;
  bool usePassword = false;
  UString password;
  {
    const CFolderLink &fl = _parentFolders.Back();
    usePassword = fl.UsePassword;
    password = fl.Password;
  }
  const HRESULT res = CopyTo(options, indices, &messages, usePassword, password);
  if (res != S_OK)
  {
    _meThumbPending.Clear();
    _meThumbTemp.Remove();
  }
}

void CPanel::MeOnThumbTimer()
{
  if (_meThumbBusy)
    return;
  _meThumbBusy = true;
  if (_meThumbNeedExtract)
  {
    _meThumbNeedExtract = false;
    KillTimer(kMeThumbTimerID);
    {
      CDisableTimerProcessing disableTimerProcessing(*this);
      MeThumbs_ExtractBatch();
    }
    if (!_meThumbPending.IsEmpty())
      SetTimer(kMeThumbTimerID, 20);
    _meThumbBusy = false;
    return;
  }

  const bool isArc = !_parentFolders.IsEmpty();
  const DWORD start = ::GetTickCount();
  const COLORREF back = Me_GetListBack();
  while (!_meThumbPending.IsEmpty() && ::GetTickCount() - start < 50)
  {
    const UInt32 real = _meThumbPending[0];
    _meThumbPending.Delete(0);
    CByteBuffer buf;
    const UString name = GetItemName(real);
    bool ok = false;
    if (!isArc)
      ok = MeGetItemImageData(real, kMeMaxThumbFileSize, buf);
    else
    {
      UString rel = GetItemRelPath(real);
      NIO::CInFile file;
      if (!file.Open(_meThumbTempDir + us2fs(rel)))
        rel = name;
      if (file.Open(_meThumbTempDir + us2fs(rel)))
      {
        UInt64 size = 0;
        if (file.GetLength(size) && size != 0 && size <= kMeMaxThumbFileSize)
        {
          buf.Alloc((size_t)size);
          size_t processed = 0;
          ok = file.ReadFull(buf, (size_t)size, processed) && processed == (size_t)size;
        }
      }
    }
    int img = -2;
    if (ok)
    {
      HBITMAP bmp = MeDecodeImageToBox(buf, buf.Size(), kMeThumbW - 8, kMeThumbH - 8, back, false);
      if (bmp)
      {
        // draw into full tile with margin
        HDC sdc = ::GetDC(NULL);
        HDC dc = ::CreateCompatibleDC(sdc);
        HDC dc2 = ::CreateCompatibleDC(sdc);
        HBITMAP tile = ::CreateCompatibleBitmap(sdc, kMeThumbW, kMeThumbH);
        HGDIOBJ o1 = ::SelectObject(dc, tile);
        HGDIOBJ o2 = ::SelectObject(dc2, bmp);
        RECT rc = { 0, 0, kMeThumbW, kMeThumbH };
        HBRUSH br = ::CreateSolidBrush(back);
        ::FillRect(dc, &rc, br);
        ::DeleteObject(br);
        ::BitBlt(dc, 4, 4, kMeThumbW - 8, kMeThumbH - 8, dc2, 0, 0, SRCCOPY);
        ::SelectObject(dc, o1);
        ::SelectObject(dc2, o2);
        ::DeleteDC(dc);
        ::DeleteDC(dc2);
        ::ReleaseDC(NULL, sdc);
        img = MeAddTile(tile);
        ::DeleteObject(tile);
        ::DeleteObject(bmp);
      }
    }
    _meThumbNames.Add(name);
    _meThumbImg.Add(img >= 0 ? img : MeTypeTile(name));
    if (img >= 0)
    {
      LVFINDINFOW fi;
      memset(&fi, 0, sizeof(fi));
      fi.flags = LVFI_PARAM;
      fi.lParam = (LPARAM)real;
      const int listIndex = (int)::SendMessageW((HWND)_listView, LVM_FINDITEMW, (WPARAM)-1, (LPARAM)&fi);
      if (listIndex >= 0)
        MeSetItemImage(listIndex, img);
    }
  }
  if (_meThumbPending.IsEmpty())
  {
    KillTimer(kMeThumbTimerID);
    _meThumbTemp.Remove();
  }
  _meThumbBusy = false;
}

// ---------------------------------------------------------------- status bar view buttons

static const int kMeViewBarWidth = 68;

void CPanel::MeCreateViewBar()
{
  _meViewBar.Attach(::CreateWindowEx(0, TOOLBARCLASSNAME, NULL, 0
      | WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS
      | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS
      | CCS_NODIVIDER | CCS_NORESIZE | CCS_NOPARENTALIGN,
      0, 0, kMeViewBarWidth, 22, (*this), NULL, g_hInstance, NULL));
  if (!_meViewBar)
    return;
  _meViewBar.ButtonStructSize();
  MeLoadViewBarImages();
  for (unsigned i = 0; i < 2; i++)
  {
    TBBUTTON but;
    memset(&but, 0, sizeof(but));
    but.iBitmap = (int)i;
    but.idCommand = (int)i + 1;
    but.fsState = TBSTATE_ENABLED;
    but.fsStyle = TBSTYLE_CHECKGROUP;
    #ifdef _UNICODE
    _meViewBar.AddButton(1, &but);
    #else
    _meViewBar.AddButtonW(1, &but);
    #endif
  }
  ::SendMessage((HWND)_meViewBar, TB_SETBUTTONSIZE, 0, MAKELONG(30, 22));
  MeUpdateViewBar();
}

void CPanel::MeUpdateViewBar()
{
  if (!_meViewBar)
    return;
  const bool thumbs = (_listViewMode == kMeListMode_Thumbs);
  ::SendMessage((HWND)_meViewBar, TB_CHECKBUTTON, 1, MAKELONG(thumbs ? FALSE : TRUE, 0));
  ::SendMessage((HWND)_meViewBar, TB_CHECKBUTTON, 2, MAKELONG(thumbs ? TRUE : FALSE, 0));
}

void CPanel::MeEnsureViewBarImages()
{
  if (!_meViewBar)
    return;
  /* Layout changes can leave the view toolbar with an empty image list.
     Restore it lazily, without recreating it on every resize. */
  if ((HIMAGELIST)_meViewImages && ImageList_GetImageCount(_meViewImages) == 2)
    return;
  MeLoadViewBarImages();
}

void CPanel::MeLayoutViewBar(int xSize, int y, int h)
{
  if (!_meViewBar)
    return;
  MeEnsureViewBarImages();
  const int sizes[5] = { 220, 320, 420, xSize - kMeViewBarWidth - 8 > 440 ? xSize - kMeViewBarWidth - 8 : 440, -1 };
  _statusBar.SetParts(5, sizes);
  const int x = xSize - kMeViewBarWidth - 4;
  _meViewBar.Move(x > 0 ? x : 0, y + (h > 24 ? (h - 24) / 2 : 0), kMeViewBarWidth, h > 24 ? 24 : h);
  ::SetWindowPos((HWND)_meViewBar, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  // force a repaint: the icons can stay blank after a layout-only refresh
  ::InvalidateRect((HWND)_meViewBar, NULL, TRUE);
}

void CPanel::MeLoadViewBarImages()
{
  if (!_meViewBar)
    return;
  _meViewBar.SetImageList(0, NULL);
  _meViewImages.Destroy();
  _meViewImages.Create(18, 18, ILC_COLOR32, 0, 2);
  const COLORREF color = MeGetTextColor();
  const EMeIcon icons[2] = { kMeIcon_ViewList, kMeIcon_ViewThumbs };
  for (unsigned i = 0; i < 2; i++)
  {
    HBITMAP bmp = MeCreateIconBitmap(icons[i], 18, color);
    if (bmp)
    {
      ImageList_Add(_meViewImages, bmp, NULL);
      ::DeleteObject(bmp);
    }
  }
  _meViewBar.SetImageList(0, _meViewImages);
}

void CPanel::MeRefreshTheme()
{
  MeLoadViewBarImages();
  if (_meViewBar)
    ::InvalidateRect((HWND)_meViewBar, NULL, TRUE);
  if (_meThumbActive)
  {
    // tiles contain background color, so we rebuild them
    _meThumbPrefix.Empty();
    RefreshListCtrl_SaveFocused();
  }
}
