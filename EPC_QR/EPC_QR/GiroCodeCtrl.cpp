#include "pch.h"
#include "GiroCodeCtrl.h"

#include "pch.h"
#include "GiroCodeCtrl.h"
#include "qrcodegen.hpp"
#include "GlobalAllocGuard.h"
#include <afxole.h>
#include <cstdlib>

namespace
{
HGLOBAL CreateDibFromBitmap( HBITMAP bitmap )
{
    BITMAP source{};
    if( ::GetObject( bitmap, sizeof( source ), &source ) != sizeof( source ) || source.bmWidth <= 0 || source.bmHeight <= 0 )
        return nullptr;

    size_t rowStride = ( static_cast<size_t>( source.bmWidth ) * 3 + 3 ) & ~static_cast<size_t>( 3 );
    size_t imageBytes = rowStride * static_cast<size_t>( source.bmHeight );
    HGLOBAL dib = ::GlobalAlloc( GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof( BITMAPINFOHEADER ) + imageBytes );
    if( dib == nullptr )
        return nullptr;

    BITMAPINFO* info = static_cast<BITMAPINFO*>( ::GlobalLock( dib ) );
    if( info == nullptr )
    {
        ::GlobalFree( dib );
        return nullptr;
    }

    info->bmiHeader.biSize = sizeof( BITMAPINFOHEADER );
    info->bmiHeader.biWidth = source.bmWidth;
    info->bmiHeader.biHeight = source.bmHeight;
    info->bmiHeader.biPlanes = 1;
    info->bmiHeader.biBitCount = 24;
    info->bmiHeader.biCompression = BI_RGB;
    info->bmiHeader.biSizeImage = static_cast<DWORD>( imageBytes );

    CClientDC screenDC( nullptr );
    int copiedLines = ::GetDIBits( screenDC.GetSafeHdc(), bitmap, 0, static_cast<UINT>( source.bmHeight ),
        reinterpret_cast<BYTE*>( info ) + sizeof( BITMAPINFOHEADER ), info, DIB_RGB_COLORS );
    ::GlobalUnlock( dib );

    if( copiedLines != source.bmHeight )
    {
        ::GlobalFree( dib );
        return nullptr;
    }

    return dib;
}
}

//using qrcodegen::QrCode;

BEGIN_MESSAGE_MAP( GiroCodeCtrl, CStatic )
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEMOVE()
END_MESSAGE_MAP()

BOOL GiroCodeCtrl::OnEraseBkgnd( CDC* )
{
    return TRUE;
}

void GiroCodeCtrl::OnLButtonDown( UINT flags, CPoint point )
{
    this->dragStartPoint = point;
    this->dragStarted = false;
    this->SetCapture();
    CStatic::OnLButtonDown( flags, point );
}

void GiroCodeCtrl::OnLButtonUp( UINT flags, CPoint point )
{
    this->dragStarted = false;
    if( GetCapture() == this )
        ReleaseCapture();
    CStatic::OnLButtonUp( flags, point );
}

void GiroCodeCtrl::OnMouseMove( UINT flags, CPoint point )
{
    if( not this->dragStarted && ( flags & MK_LBUTTON ) != 0 && this->epcData && not this->modules.empty() )
    {
        int dragX = GetSystemMetrics( SM_CXDRAG );
        int dragY = GetSystemMetrics( SM_CYDRAG );
        if( std::abs( point.x - this->dragStartPoint.x ) >= dragX || std::abs( point.y - this->dragStartPoint.y ) >= dragY )
        {
            this->dragStarted = true;
            CopyToClipboardError error{};
            HBITMAP bitmap = this->CreateQrBitmap( 10, error );
            if( bitmap != nullptr )
            {
                COleDataSource dataSource;
                FORMATETC format{ CF_BITMAP, nullptr, DVASPECT_CONTENT, -1, TYMED_GDI };
                STGMEDIUM medium{};
                medium.tymed = TYMED_GDI;
                medium.hBitmap = bitmap;
                dataSource.CacheData( CF_BITMAP, &medium, &format );

                HGLOBAL dib = CreateDibFromBitmap( bitmap );
                if( dib != nullptr )
                {
                    FORMATETC dibFormat{ CF_DIB, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
                    dataSource.CacheGlobalData( CF_DIB, dib, &dibFormat );
                }
                else
                {
                    TRACE( "Could not create CF_DIB data for QR drag-and-drop.\n" );
                }

                dataSource.DoDragDrop( DROPEFFECT_COPY );
            }
            else
            {
                TRACE( "Could not create QR bitmap for drag-and-drop (error %d).\n", static_cast<int>( error ) );
            }
        }
    }

    CStatic::OnMouseMove( flags, point );
}

void GiroCodeCtrl::OnPaint()
{
    CPaintDC dc( this );
    CRect rect;
    this->GetClientRect( &rect );

    dc.FillSolidRect( rect, RGB( 255, 255, 255 ) );

    int qrSize = static_cast<int>( this->modules.size() );
    if( qrSize == 0 )
        return;

    int quietZone    = 4;
    int totalModules = qrSize + quietZone * 2;
    int minSide      = std::min( rect.Width(), rect.Height() );
    int moduleSize   = std::max( 1, minSide / totalModules );
    int totalPx      = totalModules * moduleSize;

    int offsetX = rect.left + ( rect.Width() - totalPx ) / 2;
    int offsetY = rect.top + ( rect.Height() - totalPx ) / 2;

    for( int y = 0; y < qrSize; ++y )
    {
        for( int x = 0; x < qrSize; ++x )
        {
            if( this->modules[y][x] )
            {
                int px = offsetX + ( x + quietZone ) * moduleSize;
                int py = offsetY + ( y + quietZone ) * moduleSize;
                dc.FillSolidRect( px, py, moduleSize, moduleSize, RGB( 0, 0, 0 ) );
            }
        }
    }
}


std::string GiroCodeCtrl::ToUTF8( const CString& text )
{
    if( text.IsEmpty() )
        return {};

    CStringW wideText( text );
    int length = WideCharToMultiByte( CP_UTF8, 0, wideText, wideText.GetLength(), nullptr, 0, nullptr, nullptr );
    std::string utf8( length, '\0' );
    WideCharToMultiByte( CP_UTF8, 0, wideText, wideText.GetLength(), utf8.data(), length, nullptr, nullptr );
    return utf8;
}

bool GiroCodeCtrl::SetEPCData( const EPCString& epcDataIn )
{
    this->modules.clear();
	this->epcData = epcDataIn;

    if( not this->epcData)
    {
        if( this->GetSafeHwnd() )
            this->Invalidate();
        return false;
    }

    try
    {
        std::string utf8Payload = ToUTF8( this->epcData.value );
        qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText( utf8Payload.c_str(), qrcodegen::QrCode::Ecc::MEDIUM );

        int size = qr.getSize();
        this->modules.assign( size, std::vector<bool>( size, false ) );
        for( int y = 0; y < size; ++y )
        {
            for( int x = 0; x < size; ++x )
                this->modules[y][x] = qr.getModule( x, y );
        }
    }
    catch( ... )
    {
        this->modules.clear();
    }

    if( this->GetSafeHwnd() )
        this->Invalidate();

    return not this->modules.empty();
}

void GiroCodeCtrl::Clear()
{
    this->modules.clear();
    if( this->GetSafeHwnd() )
        this->Invalidate();
}

HBITMAP GiroCodeCtrl::CreateQrBitmap( int pixelsPerModule, CopyToClipboardError& error ) const
{
    error = CopyToClipboardError::bitmap;
    if( not this->epcData || this->modules.empty() || pixelsPerModule < 1 )
    {
        error = CopyToClipboardError::nodata;
        return nullptr;
    }

    int qrSize = static_cast<int>( this->modules.size() );
    int quietZone = 4;
    int totalModules = qrSize + quietZone * 2;
    int imageSize = totalModules * pixelsPerModule;

    CClientDC screenDC( nullptr );
    CDC memDC;
    if( not memDC.CreateCompatibleDC( &screenDC ) )
    {
        error = CopyToClipboardError::devicecontext;
        return nullptr;
    }

    CBitmap bitmap;
    if( not bitmap.CreateCompatibleBitmap( &screenDC, imageSize, imageSize ) )
        return nullptr;

    CBitmap* oldBitmap = memDC.SelectObject( &bitmap );
    if( oldBitmap == nullptr )
        return nullptr;

    memDC.FillSolidRect( 0, 0, imageSize, imageSize, RGB( 255, 255, 255 ) );
    for( int y = 0; y < qrSize; ++y )
    {
        for( int x = 0; x < qrSize; ++x )
        {
            if( this->modules[y][x] )
            {
                int px = ( x + quietZone ) * pixelsPerModule;
                int py = ( y + quietZone ) * pixelsPerModule;
                memDC.FillSolidRect( px, py, pixelsPerModule, pixelsPerModule, RGB( 0, 0, 0 ) );
            }
        }
    }

    memDC.SelectObject( oldBitmap );
    error = CopyToClipboardError::none;
    return static_cast<HBITMAP>( bitmap.Detach() );
}

CopyToClipboardError GiroCodeCtrl::CopyToClipboard( GiroCodeCtrl::toCB was, int pixelsPerModule ) const
{
	if( not this->epcData )
		return CopyToClipboardError::nodata;

    int qrSize = static_cast<int>( this->modules.size() );
    if( qrSize == 0 || pixelsPerModule < 1 )
        return CopyToClipboardError::nodata;

	if( (was & (toCB::qr|toCB::text))==0 )
		return CopyToClipboardError::nothing_copied;

    if( not ::OpenClipboard( this->GetSafeHwnd() ) )
        return CopyToClipboardError::openclipboard;
    struct CloseClipboardOnExit{ ~CloseClipboardOnExit() { ::CloseClipboard(); } } closeClipboardGuard;
    ::EmptyClipboard();
	
	if( was & toCB::qr )
	{
		CopyToClipboardError bitmapError{};
		HBITMAP clipboardBitmap = this->CreateQrBitmap( pixelsPerModule, bitmapError );
		if( clipboardBitmap == nullptr )
			return bitmapError;

		if( ::SetClipboardData( CF_BITMAP, clipboardBitmap ) == nullptr )
		{
			::DeleteObject( clipboardBitmap );
			return CopyToClipboardError::clipboarddata;
		}
	}

	if( was & toCB::text )
    // Format B: Der EPC-Payload als Unicode-Text (CF_UNICODETEXT)
    {
        // Für Windows-Editoren \n in \r\n wandeln
        CString winText = this->epcData.value;
        winText.Replace( _T("\n"), _T("\r\n") );

        size_t bytes = ( winText.GetLength() + 1 ) * sizeof( wchar_t );
        GlobalAllocGuard globalMem( bytes, GMEM_MOVEABLE );
        if( not globalMem )
            return CopyToClipboardError::globalalloc;

        {
            GlobalLockGuard lockedMem( globalMem );
            if( not lockedMem )
                return CopyToClipboardError::globallock;

            memcpy( lockedMem, winText.GetString(), bytes );
        }

        if( ::SetClipboardData( CF_UNICODETEXT, globalMem ) == nullptr )
            return CopyToClipboardError::clipboarddata;

        //::SetClipboardData gibt den Besitz des globalen Speichers an das System ab, daher muss globalMem.release() aufgerufen werden, um zu verhindern, dass der Speicher beim Verlassen des Gültigkeitsbereichs freigegeben wird.
        globalMem.release();
    }

    return CopyToClipboardError::none;//alles ohne fehler ausgegeben
}
