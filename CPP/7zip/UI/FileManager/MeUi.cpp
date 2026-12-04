// MeUi.cpp : meZip UI helpers (GDI+ icon drawing and image decoding)

#include "StdAfx.h"

#include <objbase.h>

#include "../../../Windows/Registry.h"

#include "MeUi.h"
#include "RegistryUtils.h"

#ifdef ZIP7_DARKMODE
#include "../../../../DarkMode/lib/include/Darkmodelib.h"
#endif

/*
  GDI+ is loaded dynamically (LoadLibrary), using the flat API,
  so we don't need gdiplus.lib or GDI+ C++ headers.
*/

namespace {

typedef int GpStatus;
typedef void * GpHandle;

struct CGdipStartupInput
{
  UINT32 GdiplusVersion;
  void *DebugEventCallback;
  BOOL SuppressBackgroundThread;
  BOOL SuppressExternalCodecs;
};

struct CGdipPointF { float X, Y; };

#define GDIP_CALL __stdcall

typedef GpStatus (GDIP_CALL *Func_Startup)(ULONG_PTR *token, const CGdipStartupInput *input, void *output);
typedef void     (GDIP_CALL *Func_Shutdown)(ULONG_PTR token);
typedef GpStatus (GDIP_CALL *Func_BitmapFromStream)(IStream *stream, GpHandle *bitmap);
typedef GpStatus (GDIP_CALL *Func_BitmapFromScan0)(int w, int h, int stride, int format, BYTE *scan0, GpHandle *bitmap);
typedef GpStatus (GDIP_CALL *Func_GraphicsFromImage)(GpHandle image, GpHandle *graphics);
typedef GpStatus (GDIP_CALL *Func_Delete)(GpHandle h);
typedef GpStatus (GDIP_CALL *Func_GetDim)(GpHandle image, UINT *v);
typedef GpStatus (GDIP_CALL *Func_SetMode)(GpHandle graphics, int mode);
typedef GpStatus (GDIP_CALL *Func_Clear)(GpHandle graphics, UINT32 color);
typedef GpStatus (GDIP_CALL *Func_DrawImageRectI)(GpHandle graphics, GpHandle image, int x, int y, int w, int h);
typedef GpStatus (GDIP_CALL *Func_CreatePen)(UINT32 color, float width, int unit, GpHandle *pen);
typedef GpStatus (GDIP_CALL *Func_PenCap)(GpHandle pen, int startCap, int endCap, int dashCap);
typedef GpStatus (GDIP_CALL *Func_PenJoin)(GpHandle pen, int join);
typedef GpStatus (GDIP_CALL *Func_DrawLine)(GpHandle g, GpHandle pen, float x1, float y1, float x2, float y2);
typedef GpStatus (GDIP_CALL *Func_DrawRect)(GpHandle g, GpHandle pen, float x, float y, float w, float h);
typedef GpStatus (GDIP_CALL *Func_DrawArc)(GpHandle g, GpHandle pen, float x, float y, float w, float h, float start, float sweep);
typedef GpStatus (GDIP_CALL *Func_DrawLines)(GpHandle g, GpHandle pen, const CGdipPointF *pts, int count);
typedef GpStatus (GDIP_CALL *Func_ScaleWorld)(GpHandle g, float sx, float sy, int order);
typedef GpStatus (GDIP_CALL *Func_HBitmapFromBitmap)(GpHandle bitmap, HBITMAP *hbm, UINT32 background);

struct CGdip
{
  HMODULE Lib;
  ULONG_PTR Token;
  bool Ok;
  Func_Shutdown Shutdown;
  Func_BitmapFromStream BitmapFromStream;
  Func_BitmapFromScan0 BitmapFromScan0;
  Func_GraphicsFromImage GraphicsFromImage;
  Func_Delete DeleteGraphics;
  Func_Delete DisposeImage;
  Func_Delete DeletePen;
  Func_GetDim GetWidth;
  Func_GetDim GetHeight;
  Func_SetMode SetSmoothing;
  Func_SetMode SetInterpolation;
  Func_SetMode SetPixelOffset;
  Func_Clear Clear;
  Func_DrawImageRectI DrawImageRectI;
  Func_CreatePen CreatePen;
  Func_PenCap PenCap;
  Func_PenJoin PenJoin;
  Func_DrawLine DrawLine;
  Func_DrawRect DrawRect;
  Func_DrawArc DrawArc;
  Func_DrawLines DrawLines;
  Func_ScaleWorld ScaleWorld;
  Func_HBitmapFromBitmap HBitmapFromBitmap;

  CGdip(): Lib(NULL), Token(0), Ok(false) {}
};

static CGdip g_Gdip;
static bool g_GdipTried = false;

template <class T>
static bool GetFunc(HMODULE lib, const char *name, T &f)
{
  f = (T)(void *)::GetProcAddress(lib, name);
  return f != NULL;
}

} // namespace

bool MeGdiplus_Init()
{
  if (g_GdipTried)
    return g_Gdip.Ok;
  g_GdipTried = true;
  CGdip &g = g_Gdip;
  g.Lib = ::LoadLibraryA("gdiplus.dll");
  if (!g.Lib)
    return false;
  Func_Startup startup = NULL;
  bool ok = GetFunc(g.Lib, "GdiplusStartup", startup);
  ok = ok && GetFunc(g.Lib, "GdiplusShutdown", g.Shutdown);
  ok = ok && GetFunc(g.Lib, "GdipCreateBitmapFromStream", g.BitmapFromStream);
  ok = ok && GetFunc(g.Lib, "GdipCreateBitmapFromScan0", g.BitmapFromScan0);
  ok = ok && GetFunc(g.Lib, "GdipGetImageGraphicsContext", g.GraphicsFromImage);
  ok = ok && GetFunc(g.Lib, "GdipDeleteGraphics", g.DeleteGraphics);
  ok = ok && GetFunc(g.Lib, "GdipDisposeImage", g.DisposeImage);
  ok = ok && GetFunc(g.Lib, "GdipDeletePen", g.DeletePen);
  ok = ok && GetFunc(g.Lib, "GdipGetImageWidth", g.GetWidth);
  ok = ok && GetFunc(g.Lib, "GdipGetImageHeight", g.GetHeight);
  ok = ok && GetFunc(g.Lib, "GdipSetSmoothingMode", g.SetSmoothing);
  ok = ok && GetFunc(g.Lib, "GdipSetInterpolationMode", g.SetInterpolation);
  ok = ok && GetFunc(g.Lib, "GdipSetPixelOffsetMode", g.SetPixelOffset);
  ok = ok && GetFunc(g.Lib, "GdipGraphicsClear", g.Clear);
  ok = ok && GetFunc(g.Lib, "GdipDrawImageRectI", g.DrawImageRectI);
  ok = ok && GetFunc(g.Lib, "GdipCreatePen1", g.CreatePen);
  ok = ok && GetFunc(g.Lib, "GdipSetPenLineCap197819", g.PenCap);
  ok = ok && GetFunc(g.Lib, "GdipSetPenLineJoin", g.PenJoin);
  ok = ok && GetFunc(g.Lib, "GdipDrawLine", g.DrawLine);
  ok = ok && GetFunc(g.Lib, "GdipDrawRectangle", g.DrawRect);
  ok = ok && GetFunc(g.Lib, "GdipDrawArc", g.DrawArc);
  ok = ok && GetFunc(g.Lib, "GdipDrawLines", g.DrawLines);
  ok = ok && GetFunc(g.Lib, "GdipScaleWorldTransform", g.ScaleWorld);
  ok = ok && GetFunc(g.Lib, "GdipCreateHBITMAPFromBitmap", g.HBitmapFromBitmap);
  if (ok)
  {
    CGdipStartupInput input;
    input.GdiplusVersion = 1;
    input.DebugEventCallback = NULL;
    input.SuppressBackgroundThread = FALSE;
    input.SuppressExternalCodecs = FALSE;
    ok = (startup(&g.Token, &input, NULL) == 0);
  }
  g.Ok = ok;
  if (!ok)
  {
    ::FreeLibrary(g.Lib);
    g.Lib = NULL;
  }
  return ok;
}

void MeGdiplus_Shutdown()
{
  if (g_Gdip.Ok)
  {
    g_Gdip.Shutdown(g_Gdip.Token);
    g_Gdip.Ok = false;
  }
  if (g_Gdip.Lib)
  {
    ::FreeLibrary(g_Gdip.Lib);
    g_Gdip.Lib = NULL;
  }
}

// ---------------------------------------------------------------- theme

bool MeIsDarkUi()
{
#ifdef ZIP7_DARKMODE
  return dmlib::isEnabled() && dmlib::isThemeDark();
#else
  return false;
#endif
}

/* The colors of all meZip-drawn parts (toolbar icons, thumbnails, sidebar) come
   from the active theme, so they follow System / Light / Dark together with the
   controls themed by dmlib. */
COLORREF MeGetTextColor()
{
#ifdef ZIP7_DARKMODE
  if (dmlib::isEnabled())
    return dmlib::getViewTextColor();
#endif
  return ::GetSysColor(COLOR_WINDOWTEXT);
}

COLORREF MeGetBackColor()
{
#ifdef ZIP7_DARKMODE
  if (dmlib::isEnabled())
    return dmlib::getViewBackgroundColor();
#endif
  return ::GetSysColor(COLOR_WINDOW);
}

// ---------------------------------------------------------------- icons

static UINT32 ToArgb(COLORREF c, unsigned alpha = 0xFF)
{
  return ((UINT32)alpha << 24) | ((UINT32)GetRValue(c) << 16) | ((UINT32)GetGValue(c) << 8) | GetBValue(c);
}

namespace {
struct CDraw
{
  GpHandle G;
  GpHandle Pen;
  void Line(float x1, float y1, float x2, float y2) { g_Gdip.DrawLine(G, Pen, x1, y1, x2, y2); }
  void Rect(float x, float y, float w, float h) { g_Gdip.DrawRect(G, Pen, x, y, w, h); }
  void Ellipse(float x, float y, float w, float h) { g_Gdip.DrawArc(G, Pen, x, y, w, h, 0, 360); }
  void Poly(const float *xy, int n)
  {
    CGdipPointF pts[8];
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) { pts[i].X = xy[i * 2]; pts[i].Y = xy[i * 2 + 1]; }
    g_Gdip.DrawLines(G, Pen, pts, n);
  }
  void Dot(float x, float y) { Line(x, y, x + 0.1f, y); }
};
}

HBITMAP MeCreateIconBitmap(EMeIcon icon, int size, COLORREF color)
{
  if (!MeGdiplus_Init())
    return NULL;
  GpHandle bmp = NULL, g = NULL, pen = NULL;
  HBITMAP hbm = NULL;
  // PixelFormat32bppPARGB = 0xE200B
  if (g_Gdip.BitmapFromScan0(size, size, 0, 0xE200B, NULL, &bmp) != 0 || !bmp)
    return NULL;
  if (g_Gdip.GraphicsFromImage(bmp, &g) == 0 && g)
  {
    g_Gdip.SetSmoothing(g, 4); // AntiAlias
    g_Gdip.SetPixelOffset(g, 4); // Half
    g_Gdip.Clear(g, 0);
    const float scale = (float)size / 24.0f;
    g_Gdip.ScaleWorld(g, scale, scale, 0);
    if (g_Gdip.CreatePen(ToArgb(color), 1.6f, 2 /* UnitPixel */, &pen) == 0 && pen)
    {
      g_Gdip.PenCap(pen, 2, 2, 2); // round
      g_Gdip.PenJoin(pen, 2);      // round
      CDraw d; d.G = g; d.Pen = pen;
      switch (icon)
      {
        case kMeIcon_Open:
        {
          static const float br[] = { 11,5, 4,5, 4,19, 11,19 };
          static const float ar[] = { 16,7, 21,12, 16,17 };
          d.Poly(br, 4); d.Line(9, 12, 21, 12); d.Poly(ar, 3);
          break;
        }
        case kMeIcon_Extract:
        {
          static const float ar[] = { 8.5f,13.5f, 12,17, 15.5f,13.5f };
          d.Rect(4.5f, 3, 15, 18); d.Line(12, 3, 12, 8); d.Line(12, 8.5f, 12, 17); d.Poly(ar, 3);
          break;
        }
        case kMeIcon_New:
          d.Rect(4.5f, 3, 15, 18);
          d.Line(10, 6, 14, 6); d.Line(10, 10, 14, 10); d.Line(10, 14, 14, 14);
          d.Rect(10.5f, 16.5f, 3, 2.5f);
          break;
        case kMeIcon_Add:
          d.Rect(4, 4, 16, 16); d.Line(12, 8, 12, 16); d.Line(8, 12, 16, 12);
          break;
        case kMeIcon_Delete:
          d.Rect(4, 4, 16, 16); d.Line(8, 12, 16, 12);
          break;
        case kMeIcon_Test:
        {
          static const float c1[] = { 3,6, 5,8, 9,4 };
          static const float c2[] = { 3,12.5f, 5,14.5f, 9,10.5f };
          d.Poly(c1, 3); d.Poly(c2, 3);
          d.Line(12, 6, 21, 6); d.Line(12, 12.5f, 21, 12.5f);
          d.Line(4, 17, 8, 21); d.Line(8, 17, 4, 21); d.Line(12, 19, 21, 19);
          break;
        }
        case kMeIcon_Columns:
          d.Rect(3, 5, 18, 14); d.Line(3, 10, 21, 10); d.Line(9, 5, 9, 19); d.Line(15, 5, 15, 19);
          break;
        case kMeIcon_CodePage:
          d.Ellipse(3, 3, 18, 18); d.Ellipse(8, 3, 8, 18); d.Line(3, 12, 21, 12);
          d.Line(4.5f, 7.5f, 19.5f, 7.5f); d.Line(4.5f, 16.5f, 19.5f, 16.5f);
          break;
        case kMeIcon_ViewList:
          d.Dot(4, 7); d.Dot(4, 12); d.Dot(4, 17);
          d.Line(8, 7, 20, 7); d.Line(8, 12, 20, 12); d.Line(8, 17, 20, 17);
          break;
        case kMeIcon_ViewThumbs:
        {
          static const float m[] = { 3,17, 9,11, 14,16, 17,13, 21,17 };
          d.Rect(3, 4, 18, 16); d.Poly(m, 5); d.Ellipse(14.5f, 6.5f, 3, 3);
          break;
        }
      }
      g_Gdip.DeletePen(pen);
    }
    g_Gdip.DeleteGraphics(g);
  }
  g_Gdip.HBitmapFromBitmap(bmp, &hbm, 0);
  g_Gdip.DisposeImage(bmp);
  return hbm;
}

// ---------------------------------------------------------------- images

bool MeIsImageFileName(const UString &name)
{
  const int dot = name.ReverseFind_Dot();
  if (dot < 0)
    return false;
  const wchar_t *ext = name.Ptr((unsigned)dot + 1);
  static const char * const k_Exts[] =
    { "png", "jpg", "jpeg", "jpe", "jfif", "gif", "bmp", "dib", "tif", "tiff", "ico" };
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(k_Exts); i++)
    if (StringsAreEqualNoCase_Ascii(ext, k_Exts[i]))
      return true;
  return false;
}

HBITMAP MeDecodeImageToBox(const void *data, size_t size, int boxW, int boxH,
    COLORREF back, bool allowEnlarge)
{
  if (!data || size == 0 || boxW <= 0 || boxH <= 0 || !MeGdiplus_Init())
    return NULL;

  HGLOBAL hg = ::GlobalAlloc(GMEM_MOVEABLE, size);
  if (!hg)
    return NULL;
  void *p = ::GlobalLock(hg);
  if (!p)
  {
    ::GlobalFree(hg);
    return NULL;
  }
  memcpy(p, data, size);
  ::GlobalUnlock(hg);

  IStream *stream = NULL;
  if (::CreateStreamOnHGlobal(hg, TRUE, &stream) != S_OK || !stream)
  {
    ::GlobalFree(hg);
    return NULL;
  }

  HBITMAP result = NULL;
  GpHandle img = NULL;
  if (g_Gdip.BitmapFromStream(stream, &img) == 0 && img)
  {
    UINT w = 0, h = 0;
    g_Gdip.GetWidth(img, &w);
    g_Gdip.GetHeight(img, &h);
    GpHandle dst = NULL, g = NULL;
    if (w != 0 && h != 0 &&
        g_Gdip.BitmapFromScan0(boxW, boxH, 0, 0xE200B, NULL, &dst) == 0 && dst)
    {
      if (g_Gdip.GraphicsFromImage(dst, &g) == 0 && g)
      {
        g_Gdip.SetInterpolation(g, 7); // HighQualityBicubic
        g_Gdip.SetSmoothing(g, 4);
        g_Gdip.SetPixelOffset(g, 4);
        g_Gdip.Clear(g, ToArgb(back));
        double sx = (double)boxW / (double)w;
        double sy = (double)boxH / (double)h;
        double s = sx < sy ? sx : sy;
        if (!allowEnlarge && s > 1.0)
          s = 1.0;
        int dw = (int)(w * s + 0.5);
        int dh = (int)(h * s + 0.5);
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
        g_Gdip.DrawImageRectI(g, img, (boxW - dw) / 2, (boxH - dh) / 2, dw, dh);
        g_Gdip.DeleteGraphics(g);
        g_Gdip.HBitmapFromBitmap(dst, &result, ToArgb(back));
      }
      g_Gdip.DisposeImage(dst);
    }
    g_Gdip.DisposeImage(img);
  }
  stream->Release();
  return result;
}
