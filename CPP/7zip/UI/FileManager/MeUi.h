// MeUi.h : meZip UI helpers (GDI+ icon drawing and image decoding)

#ifndef ZIP7_INC_ME_UI_H
#define ZIP7_INC_ME_UI_H

#include "../../../Common/MyString.h"
#include "../../../Common/MyTypes.h"

enum EMeIcon
{
  kMeIcon_Open,
  kMeIcon_Extract,
  kMeIcon_New,
  kMeIcon_Add,
  kMeIcon_Delete,
  kMeIcon_Test,
  kMeIcon_Columns,
  kMeIcon_CodePage,
  kMeIcon_ViewList,
  kMeIcon_ViewThumbs
};

/* true, if GDI+ is available (gdiplus.dll is loaded dynamically). */
bool MeGdiplus_Init();
void MeGdiplus_Shutdown();

/* true, if UI is using dark colors */
bool MeIsDarkUi();
COLORREF MeGetTextColor();
COLORREF MeGetBackColor();

/* returns 32-bit HBITMAP (premultiplied alpha), size x size. Caller must DeleteObject(). */
HBITMAP MeCreateIconBitmap(EMeIcon icon, int size, COLORREF color);

bool MeIsImageFileName(const UString &name);

/* Decodes image from memory and draws it centered into (boxW x boxH) bitmap
   (scaled down to fit, never enlarged beyond 2x if allowEnlarge is false -> not enlarged).
   Returns NULL if image can't be decoded. Caller must DeleteObject(). */
HBITMAP MeDecodeImageToBox(const void *data, size_t size, int boxW, int boxH,
    COLORREF back, bool allowEnlarge);

#endif
