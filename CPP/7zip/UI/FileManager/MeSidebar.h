// MeSidebar.h : meZip sidebar: folder tree + image preview

#ifndef ZIP7_INC_ME_SIDEBAR_H
#define ZIP7_INC_ME_SIDEBAR_H

#include "../../../Common/MyBuffer.h"
#include "../../../Common/MyCom.h"
#include "../../../Common/MyString.h"
#include "../../../Common/MyVector.h"

#include "IFolder.h"

struct CMeTreeNode
{
  UString Name;
  UString Path;                // navigable path with trailing separator
  CMyComPtr<IFolderFolder> Folder; // for archive nodes
  bool IsArc;
  bool Loaded;
  CMeTreeNode(): IsArc(false), Loaded(false) {}
};

class CMeSidebar
{
  HWND _wnd;
  HWND _tree;
  HWND _preview;
  HBITMAP _bitmap;
  CByteBuffer _previewBuf;
  bool _previewInSidebar;
  int _sidebarPreviewHeight;
  bool _syncing;
  bool _inDestroy;
  UString _rootKey;
  CObjectVector<CMeTreeNode> _nodes;

  LRESULT OnMessage(UINT message, WPARAM wParam, LPARAM lParam);

  void Layout();
  void ClearTree();
  HTREEITEM AddNode(HTREEITEM parent, CMeTreeNode &node, int image);
  void Populate(HTREEITEM item);
  HTREEITEM FindChild(HTREEITEM parent, const UString &name);
  void BuildFsRoot();
  void BuildArcRoot(const UString &archivePrefix, IFolderFolder *root, const UString &name);
  void SetPreviewBitmap(HBITMAP bmp);
  void UpdatePreview();
  int GetSysIconIndex(const UString &path, DWORD attrib);

public:
  static LRESULT CALLBACK SidebarProc_Thunk(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK PreviewProc_Thunk(HWND, UINT, WPARAM, LPARAM);
  CMeSidebar(): _wnd(NULL), _tree(NULL), _preview(NULL), _bitmap(NULL),
      _previewInSidebar(false), _sidebarPreviewHeight(0),
      _syncing(false), _inDestroy(false) {}
  ~CMeSidebar() { Destroy(); }

  HWND GetWindow() const { return _wnd; }
  HWND GetPreviewWindow() const { return _preview; }
  bool HasPreviewBitmap() const { return _bitmap != NULL; }
  bool Create(HWND parent);
  void Destroy();
  void Move(int x, int y, int w, int h);
  void Show(bool show);
  void MovePreview(int x, int y, int w, int h);
  void ShowPreview(bool show);
  /* docks the preview inside the sidebar (Bandizip style) or in the main window */
  void SetPreviewInSidebar(bool inSidebar);
  void LayoutSidebarPreview(int height);
  bool IsPreviewInSidebar() const { return _previewInSidebar; }
  bool IsCreated() const { return _wnd != NULL; }

  /* called when current folder of focused panel could be changed */
  void SyncTree();
  /* called when focused item of panel was changed */
  void OnItemChanged();
  /* called after theme / settings changes */
  void ApplyTheme();
};

#endif
