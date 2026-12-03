#include "pch.h"
#include "framework.h"
#include "EPC_QR.h"
#include "EPC_QRDlg.h"
#include "Resource.h"
#include "afxdialogex.h"

#include "EPCString.h"
#include "EPCAmount.h"
#include "AccountInfoStore.h"
#include "BicDatabase.h"
#include "SortableListDialog.h"

#include <algorithm>
#include <afxtaskdialog.h> // Oben in der .cpp (oder in pch.h) einbinden

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace
{
	constexpr UINT_PTR qrUpdateTimerId = 0x5143;
	constexpr UINT qrUpdateDelayMs = 250;

	CString LoadResourceString(UINT nID)
	{
		CString str;
		str.LoadString(nID);
		return str;
	}

	CString FormatSystemErrorMessage( CString const& message, DWORD detail )
	{
		wchar_t* systemMessage = nullptr;
		FormatMessageW( FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
					nullptr, detail, 0, reinterpret_cast<LPWSTR>( &systemMessage ), 0, nullptr );
		CString systemDetails = systemMessage == nullptr ? CString{} : CString( systemMessage );
		if( systemMessage != nullptr )
			LocalFree( systemMessage );
		systemDetails.Trim();
		CString format = LoadResourceString( IDS_ERROR_SYSTEM_DETAIL );
		CString formattedMessage;
		formattedMessage.Format( format, message.GetString(), detail,
							 systemDetails.IsEmpty() ? L"" : L": ", systemDetails.GetString() );
		return formattedMessage;
	}

	CString BicDatabaseErrorMessage( BicDatabaseError error, DWORD detail )
	{
		CString message = LoadResourceString( GetResourceId(error) );
		if( error == BicDatabaseError::httpStatus || error == BicDatabaseError::localAppData )
		{
			CString formattedMessage;
			formattedMessage.Format( message, detail );
			return formattedMessage;
		}
		return detail == 0 ? message : FormatSystemErrorMessage( message, detail );
	}

	CString AccountInfoErrorMessage( AccountInfoError error, DWORD detail )
	{
		CString message = LoadResourceString( GetResourceId(error) );
		if( error == AccountInfoError::localAppData )
		{
			CString formattedMessage;
			formattedMessage.Format( message, detail );
			return formattedMessage;
		}
		return detail == 0 ? message : FormatSystemErrorMessage( message, detail );
	}

	CString NormalizeIban( CString iban )
	{
		iban.Remove( _T(' ') );
		iban.Trim();
		iban.MakeUpper();
		return iban;
	}
}
class CAboutDlg : public CDialogEx
{
public:
    CAboutDlg() : CDialogEx( IDD_ABOUTBOX ) {}

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_ABOUTBOX };
#endif

protected:
    DECLARE_MESSAGE_MAP()
    afx_msg void OnNMClickSyslinkMit( NMHDR* pNMHDR, LRESULT* pResult );
};

BEGIN_MESSAGE_MAP( CAboutDlg, CDialogEx )
    ON_NOTIFY( NM_CLICK,  IDC_SYSLINK_MIT, &CAboutDlg::OnNMClickSyslinkMit )
    ON_NOTIFY( NM_RETURN, IDC_SYSLINK_MIT, &CAboutDlg::OnNMClickSyslinkMit )
END_MESSAGE_MAP()

void CAboutDlg::OnNMClickSyslinkMit( NMHDR*, LRESULT* pResult )
{
    static constexpr wchar_t mitText[] = //text in fliestext ohne steuerzeichen
LR"(QR Code generator library (C++): Copyright (c) Project Nayuki. (MIT License)

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.)";

	CTaskDialog dlg( mitText, _T("MIT License"), _T("Lizenzhinweis"), TDCBF_OK_BUTTON );
	dlg.SetMainIcon( TD_INFORMATION_ICON );
	dlg.SetDialogWidth( 280 ); // Breite in Dialog-Einheiten (DLUs)
	dlg.DoModal();
	*pResult = 0;
}


EPC_QRDlg::EPC_QRDlg( CWnd* parent )
    : CDialogEx( IDD_EPC_QR_DIALOG, parent ), recentAccountsPicker( LoadResourceString( IDS_RECENT_ACCOUNTS_TITLE ), this )
{
    this->icon = AfxGetApp()->LoadIcon( IDR_MAINFRAME );
    this->recentAccountsPicker.AddColumn( LoadResourceString( IDS_RECENT_ACCOUNT_NAME ), 200 );
    this->recentAccountsPicker.AddColumn( LoadResourceString( IDS_RECENT_ACCOUNT_IBAN ), 270 );
    this->recentAccountsPicker.AddColumn( LoadResourceString( IDS_RECENT_ACCOUNT_BIC ), 90 );
    this->recentAccountsPicker.AddColumn( LoadResourceString( IDS_RECENT_ACCOUNT_AMOUNT ), 65 );
    this->recentAccountsPicker.AddColumn( LoadResourceString( IDS_RECENT_ACCOUNT_PURPOSE ), 125 );
}

void EPC_QRDlg::DoDataExchange( CDataExchange* pDX )
{
    CDialogEx::DoDataExchange( pDX );
	DDX_Control( pDX, IDC_ORCODE, this->qrCodeCtrl );
	DDX_Control( pDX, IDC_TAB_INPUT, this->inputTabs );
	DDX_Control( pDX, IDC_EDIT_IBAN, this->ibanEdit );
	DDX_Control( pDX, IDC_EDIT_BIC, this->bicEdit );
	DDX_Control( pDX, IDC_EDIT_AMOUNT, this->amountEdit );
	DDX_Control( pDX, IDC_BTN_RECENT_ACCOUNTS, this->recentAccountsButton );
}

BEGIN_MESSAGE_MAP( EPC_QRDlg, CDialogEx )
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_WM_CLOSE()
	ON_WM_CONTEXTMENU()
    ON_BN_CLICKED( IDC_BTN_TOCLIPBOARD, &OnToClipboard )
    ON_BN_CLICKED( IDC_BTN_UPDATE_BIC_DATABASE, &OnUpdateBicDatabase )
    ON_BN_CLICKED( IDC_BTN_RECENT_ACCOUNTS, &OnManageRecentAccounts )
    ON_NOTIFY( TCN_SELCHANGE, IDC_TAB_INPUT, &OnInputTabChanged )
    ON_WM_CTLCOLOR()
    ON_WM_TIMER()
    ON_EN_CHANGE(IDC_EDIT_NAME,      &OnInputChanged)
    ON_EN_CHANGE(IDC_EDIT_IBAN,      &OnIbanChanged)
    ON_EN_CHANGE(IDC_EDIT_BIC,       &OnInputChanged)
    ON_EN_CHANGE(IDC_EDIT_AMOUNT,    &OnInputChanged)
    ON_EN_CHANGE(IDC_EDIT_REF,		 &OnInputChanged)
    ON_EN_CHANGE(IDC_EDIT_PURPOSE,	 &OnInputChanged)
    ON_EN_CHANGE(IDC_EDIT_TEXT_INPUT, &OnInputChanged)
END_MESSAGE_MAP()

BOOL EPC_QRDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    this->inputTabs.InsertItem( 0, LoadResourceString( IDS_INPUT_TAB_SEPA ) );
    this->inputTabs.InsertItem( 1, LoadResourceString( IDS_INPUT_TAB_TEXT ) );

    CRect tabContent;
    this->inputTabs.GetClientRect( &tabContent );
    this->inputTabs.AdjustRect( FALSE, &tabContent );
    this->inputTabs.MapWindowPoints( this, &tabContent );

    CRect qrRect;
    this->qrCodeCtrl.GetWindowRect( &qrRect );
    this->ScreenToClient( &qrRect );
    this->qrCodeCtrl.SetWindowPos( nullptr, qrRect.left, tabContent.top, qrRect.Width(), tabContent.Height(),
                                  SWP_NOZORDER | SWP_NOACTIVATE );

    this->UpdateInputTab();
    static_cast<CEdit*>( this->GetDlgItem( IDC_EDIT_TEXT_INPUT ) )->SetCueBanner( _T("Zum Beispiel eine Browseradresse") );

    CMenu* sysMenu = this->GetSystemMenu( FALSE );
    if( sysMenu != nullptr )
    {
        CString aboutMenu;
        if( aboutMenu.LoadString( IDS_ABOUTBOX ) && not aboutMenu.IsEmpty() )
        {
            sysMenu->AppendMenu( MF_SEPARATOR );
            sysMenu->AppendMenu( MF_STRING, IDM_ABOUTBOX, aboutMenu );
        }
    }

	// In EPC_QRDlg::OnInitDialog():
	static_cast<CEdit*>( this->GetDlgItem( IDC_EDIT_NAME ) )->SetCueBanner( LoadResourceString(IDS_PFLICHTFELD) );
	static_cast<CEdit*>( this->GetDlgItem( IDC_EDIT_IBAN ) )->SetCueBanner( LoadResourceString(IDS_PFLICHTFELD_IBAN) );
	static_cast<CEdit*>( this->GetDlgItem( IDC_EDIT_BIC ) )->SetCueBanner ( LoadResourceString(IDS_PFLICHTFELD_BIC) );

	this->GetDlgItemText( IDC_STATIC_BIC, this->baseBicLabel );

	this->toolTip.Create( this );
	this->toolTip.SetMaxTipWidth( 400 ); // Aktiviert mehrzeilige Tooltips (max. 300 Pixel breit)
	this->toolTip.AddTool( this->GetDlgItem( IDC_ORCODE ), LoadResourceString( IDS_TOOLTIP_DRAG_QR ) );
	this->toolTip.AddTool( this->GetDlgItem( IDC_BTN_TOCLIPBOARD ), LoadResourceString(IDS_TOOLTIP_COPY_QR) );
	this->toolTip.AddTool( this->GetDlgItem( IDC_BTN_UPDATE_BIC_DATABASE ), LoadResourceString(IDS_TOOLTIP_UPDATE_BIC_DATABASE) );
	this->toolTip.AddTool( this->GetDlgItem( IDC_EDIT_IBAN ), LoadResourceString(IDS_TOOLTIP_IBAN_BANKNAME) );
	this->toolTip.Activate( TRUE );

    this->SetIcon( this->icon, TRUE );
    this->SetIcon( this->icon, FALSE );

	auto accountLoadResult = AccountInfoStore::Load();
	if( accountLoadResult )
	{
		this->recentAccounts = std::move( accountLoadResult.accounts );
		if( this->recentAccounts.empty() )
		{
			this->GetDlgItem( IDC_BTN_RECENT_ACCOUNTS )->EnableWindow( FALSE );
			this->initialAccountInfo.name = _T( "Max Mustermann" );
			this->initialAccountInfo.iban = _T( "DE89370400440532013000" );
			this->initialAccountInfo.bic = _T( "COBADEFFXXX" );
			this->initialAccountInfo.amount = _T( "1.234,54" );
			this->initialAccountInfo.purpose = _T( "Test-Ueberweisung" );
		}
		else
		{
			this->initialAccountInfo = this->recentAccounts.front();
		}

		this->SetDlgItemText( IDC_EDIT_NAME, this->initialAccountInfo.name );
		this->SetDlgItemText( IDC_EDIT_IBAN, this->initialAccountInfo.iban );
		this->SetDlgItemText( IDC_EDIT_BIC, this->initialAccountInfo.bic );
		this->SetDlgItemText( IDC_EDIT_AMOUNT, this->initialAccountInfo.amount );
		this->SetDlgItemText( IDC_EDIT_PURPOSE, this->initialAccountInfo.purpose );
		this->UpdateRecentAccountsCombo();
	}
	else
	{
		this->GetDlgItem( IDC_BTN_RECENT_ACCOUNTS )->EnableWindow( FALSE );
		this->MessageBox( AccountInfoErrorMessage( accountLoadResult.error, accountLoadResult.errorDetail ),
					  _T("Kontodaten"), MB_ICONWARNING );
	}

	auto bicDatabaseLoadResult = BicDatabase::Load();
	if( not bicDatabaseLoadResult )
		this->MessageBox( BicDatabaseErrorMessage( bicDatabaseLoadResult.error, bicDatabaseLoadResult.errorDetail ),
					  _T("BIC-Datenbank"), MB_ICONWARNING );
	else
		this->OnIbanChanged();

	this->UpdateQrCode();
	return TRUE;
}

void EPC_QRDlg::OnSysCommand( UINT id, LPARAM lParam )
{
    if( ( id & 0xFFF0 ) == IDM_ABOUTBOX )
    {
        CAboutDlg aboutDlg;
        aboutDlg.DoModal();
    }
    else
    {
        CDialogEx::OnSysCommand( id, lParam );
    }
}

BOOL EPC_QRDlg::PreTranslateMessage( MSG* msg )
{
    if( this->toolTip.GetSafeHwnd() != nullptr )
        this->toolTip.RelayEvent( msg );

    if( msg->message == WM_KEYDOWN && msg->wParam == VK_RETURN )
    {
        CWnd* focused = this->GetFocus();
        bool shiftPressed = ( ::GetKeyState( VK_SHIFT ) & 0x8000 ) != 0;
        bool insertTextLineBreak = focused != nullptr &&
            focused->GetDlgCtrlID() == IDC_EDIT_TEXT_INPUT && shiftPressed;
        if( focused != nullptr && focused->GetDlgCtrlID() != IDC_EDIT_PURPOSE && !insertTextLineBreak )
        {
            UINT dlgCode = static_cast<UINT>( focused->SendMessage( WM_GETDLGCODE ) );
            if( ( dlgCode & DLGC_BUTTON ) == 0 )
            {
                this->NextDlgCtrl();
                return TRUE;
            }
        }
    }

    return CDialogEx::PreTranslateMessage( msg );
}


void EPC_QRDlg::OnPaint()
{
    if( this->IsIconic() )
    {
        CPaintDC dc( this );
        this->SendMessage( WM_ICONERASEBKGND, reinterpret_cast<WPARAM>( dc.GetSafeHdc() ), 0 );

        int cxIcon = GetSystemMetrics( SM_CXICON );
        int cyIcon = GetSystemMetrics( SM_CYICON );
        CRect rect;
        this->GetClientRect( &rect );
        int x = ( rect.Width() - cxIcon + 1 ) / 2;
        int y = ( rect.Height() - cyIcon + 1 ) / 2;

        dc.DrawIcon( x, y, this->icon );
    }
    else
    {
        CDialogEx::OnPaint();
    }
}

HCURSOR EPC_QRDlg::OnQueryDragIcon()
{
    return static_cast<HCURSOR>( this->icon );
}
void EPC_QRDlg::OnToClipboard()
{
    //// Erst aktuellen QR-Code erzeugen (falls noch nicht geschehen) und dann kopieren
    //this->UpdateQrCode();

    if( auto erg = this->qrCodeCtrl.CopyToClipboard(GiroCodeCtrl::toCB::qr); Success(erg) )
		AfxMessageBox( IDS_CBCOPY_QR_OK, MB_ICONINFORMATION );
	else
		AfxMessageBox( IDS_CBCOPY_ERROR, MB_ICONERROR );
}
// Rechtsklick auf "Kopieren" -> EPC-Rohdaten als Text (für Editoren / Debug)
void EPC_QRDlg::OnContextMenu( CWnd* wnd, CPoint point )
{
    if( wnd != nullptr && wnd->GetDlgCtrlID() == IDC_BTN_TOCLIPBOARD )
    {
        //this->UpdateQrCode();

        if( auto erg = this->qrCodeCtrl.CopyToClipboard(GiroCodeCtrl::toCB::text); Success(erg) )
            AfxMessageBox( IDS_CBCOPY_TEXT_OK, MB_ICONINFORMATION );
	else
		AfxMessageBox( IDS_CBCOPY_ERROR, MB_ICONERROR );
        return;
    }

    CDialogEx::OnContextMenu( wnd, point );
}

EPCString EPC_QRDlg::GenerateEPCString()
{
    CString name, iban, bic, amountText, reference, purpose;
    this->GetDlgItemText( IDC_EDIT_NAME,    name );
    this->GetDlgItemText( IDC_EDIT_IBAN,    iban );
    this->GetDlgItemText( IDC_EDIT_BIC,     bic );
    this->GetDlgItemText( IDC_EDIT_AMOUNT,  amountText );
    this->GetDlgItemText( IDC_EDIT_REF,     reference );
    this->GetDlgItemText( IDC_EDIT_PURPOSE, purpose );

	return ::GenerateEPCString( name, iban, bic, this->amountEdit.GetAmount(), reference, purpose );
}

void EPC_QRDlg::GenerateQr(EPCString const & epc)
{
    if( epc )
    {
        this->qrCodeCtrl.SetEPCData( epc );
        return;
    }

    this->qrCodeCtrl.Clear();

	if( not Success(epc.error) )
	{
		UINT resourceId = GetResourceId( epc.error );
		this->MessageBox( LoadResourceString(resourceId), _T("Fehler"), MB_ICONWARNING );
	}
}

void EPC_QRDlg::OnCancel()
{
    this->SaveAccountInfoIfChanged();
    CDialogEx::OnCancel();
}

void EPC_QRDlg::OnClose()
{
    this->SaveAccountInfoIfChanged();
    CDialogEx::OnClose();
}

void EPC_QRDlg::SaveAccountInfoIfChanged()
{
    AccountInfo currentAccountInfo;
    this->GetDlgItemText( IDC_EDIT_NAME, currentAccountInfo.name );
    this->GetDlgItemText( IDC_EDIT_IBAN, currentAccountInfo.iban );
    this->GetDlgItemText( IDC_EDIT_BIC, currentAccountInfo.bic );
    this->GetDlgItemText( IDC_EDIT_AMOUNT, currentAccountInfo.amount );
    this->GetDlgItemText( IDC_EDIT_PURPOSE, currentAccountInfo.purpose );

    if( currentAccountInfo != this->initialAccountInfo )
    {
        CString currentIban = NormalizeIban( currentAccountInfo.iban );
        auto existing = std::find_if( this->recentAccounts.begin(), this->recentAccounts.end(),
            [&currentAccountInfo, &currentIban]( AccountInfo const& account )
            {
                CString savedIban = NormalizeIban( account.iban );
                if( not currentIban.IsEmpty() )
                    return savedIban == currentIban;
                return savedIban.IsEmpty() && account.name == currentAccountInfo.name &&
                       account.bic == currentAccountInfo.bic;
            } );

        if( existing != this->recentAccounts.end() )
            this->recentAccounts.erase( existing );
        this->recentAccounts.insert( this->recentAccounts.begin(), currentAccountInfo );

        auto saveResult = AccountInfoStore::Save( this->recentAccounts );
        if( not saveResult )
            this->MessageBox( AccountInfoErrorMessage( saveResult.error, saveResult.errorDetail ),
                          LoadResourceString( IDS_ACCOUNT_SAVE_FAILED_TITLE ), MB_ICONWARNING );
    }
}

void EPC_QRDlg::OnManageRecentAccounts()
{
    if( this->recentAccounts.empty() )
        return;

    this->recentAccountsPicker.ResetRows();
    for( std::size_t index = 0; index < this->recentAccounts.size(); ++index )
    {
        AccountInfo const& account = this->recentAccounts[index];
        this->recentAccountsPicker.AddRow( index,
            { account.name, account.iban, account.bic, account.amount, account.purpose } );
    }
    this->recentAccountsPicker.SetInitialSelectedKey( this->selectedRecentAccountIndex.value_or( 0 ) );
    if( not this->recentAccountsPicker.ShowDropdown( &this->recentAccountsButton,
        [this]( std::optional<std::size_t> selectedKey, std::vector<std::size_t> const& deletedKeys )
        {
            this->ApplyRecentAccountChanges( selectedKey, deletedKeys );
        } ) )
        this->MessageBox( LoadResourceString( IDS_ACCOUNT_PICKER_OPEN_FAILED ), LoadResourceString( IDS_ACCOUNT_DIALOG_TITLE ), MB_ICONWARNING );
}

void EPC_QRDlg::UpdateRecentAccountsCombo( AccountInfo const* selectedAccount )
{
    this->selectedRecentAccountIndex.reset();
    if( selectedAccount != nullptr )
    {
        auto selected = std::find( this->recentAccounts.begin(), this->recentAccounts.end(), *selectedAccount );
        if( selected != this->recentAccounts.end() )
            this->selectedRecentAccountIndex = static_cast<std::size_t>( std::distance( this->recentAccounts.begin(), selected ) );
    }
    if( not this->selectedRecentAccountIndex && not this->recentAccounts.empty() )
        this->selectedRecentAccountIndex = 0;

    this->recentAccountsButton.SetWindowText( LoadResourceString( IDS_RECENT_ACCOUNT_SELECT_BUTTON ) );
    this->recentAccountsButton.EnableWindow( not this->recentAccounts.empty() );
}

void EPC_QRDlg::ApplyRecentAccountChanges( std::optional<std::size_t> selectedKey,
    std::vector<std::size_t> const& deletedKeys )
{
    std::optional<AccountInfo> selectedAccount;
    if( selectedKey && *selectedKey < this->recentAccounts.size() )
        selectedAccount = this->recentAccounts[*selectedKey];
    if( not deletedKeys.empty() )
    {
        std::vector<AccountInfo> remainingAccounts;
        remainingAccounts.reserve( this->recentAccounts.size() - deletedKeys.size() );
        CString initialIban = NormalizeIban( this->initialAccountInfo.iban );
        bool activeAccountDeleted = false;
        for( std::size_t index = 0; index < this->recentAccounts.size(); ++index )
        {
            AccountInfo const& account = this->recentAccounts[index];
            if( std::find( deletedKeys.begin(), deletedKeys.end(), index ) == deletedKeys.end() )
            {
                remainingAccounts.push_back( account );
                continue;
            }

            CString accountIban = NormalizeIban( account.iban );
            activeAccountDeleted = activeAccountDeleted ||
                ( not initialIban.IsEmpty() && accountIban == initialIban ) ||
                ( initialIban.IsEmpty() && accountIban.IsEmpty() &&
                  account.name == this->initialAccountInfo.name && account.bic == this->initialAccountInfo.bic );
        }

        auto saveResult = AccountInfoStore::Save( remainingAccounts );
        if( not saveResult )
            this->MessageBox( AccountInfoErrorMessage( saveResult.error, saveResult.errorDetail ),
                          LoadResourceString( IDS_ACCOUNT_SAVE_FAILED_TITLE ), MB_ICONWARNING );
        else
        {
            this->recentAccounts = std::move( remainingAccounts );
            this->UpdateRecentAccountsCombo( selectedAccount ? &*selectedAccount : nullptr );
            if( activeAccountDeleted )
            {
                this->GetDlgItemText( IDC_EDIT_NAME, this->initialAccountInfo.name );
                this->GetDlgItemText( IDC_EDIT_IBAN, this->initialAccountInfo.iban );
                this->GetDlgItemText( IDC_EDIT_BIC, this->initialAccountInfo.bic );
                this->GetDlgItemText( IDC_EDIT_AMOUNT, this->initialAccountInfo.amount );
                this->GetDlgItemText( IDC_EDIT_PURPOSE, this->initialAccountInfo.purpose );
            }
        }
    }

    if( selectedAccount )
    {
        this->SetDlgItemText( IDC_EDIT_NAME, selectedAccount->name );
        this->SetDlgItemText( IDC_EDIT_IBAN, selectedAccount->iban );
        this->SetDlgItemText( IDC_EDIT_BIC, selectedAccount->bic );
        this->SetDlgItemText( IDC_EDIT_AMOUNT, selectedAccount->amount );
        this->SetDlgItemText( IDC_EDIT_PURPOSE, selectedAccount->purpose );
        this->UpdateRecentAccountsCombo( &*selectedAccount );
        this->autoFilledBic.Empty();
        this->UpdateQrCode();
        this->amountEdit.SetFocus();
        this->amountEdit.SetSel( 0, -1 );
    }
}

void EPC_QRDlg::OnUpdateBicDatabase()
{
    CWaitCursor wait;
    auto updateResult = BicDatabase::UpdateFromInternet();
    if( updateResult )
    {
        CString message;
        message.Format( _T("Die lokale Deutschland-BIC-Datenbank wurde mit %zu Zuordnungen aktualisiert."),
                        updateResult.updatedCount );
        this->MessageBox( message, _T("BIC-Datenbank"), MB_ICONINFORMATION );
        this->OnIbanChanged();
    }
    else
    {
        this->MessageBox( BicDatabaseErrorMessage( updateResult.error, updateResult.errorDetail ),
                      _T("BIC-Datenbank konnte nicht aktualisiert werden"), MB_ICONWARNING );
    }
}

void EPC_QRDlg::OnIbanChanged()
{
    CString iban;
    this->GetDlgItemText( IDC_EDIT_IBAN, iban );
    auto lookupResult = BicDatabase::FindGermanIbanBic( iban );
    CString bankTooltip;
    if( lookupResult && not lookupResult.bankName.IsEmpty() )
    {
        bankTooltip = LoadResourceString(IDS_TOOLTIP_IBAN_BANK_PREFIX);
        bankTooltip += lookupResult.bankName;
    }
    else if( NormalizeIban( iban ).Left( 2 ) == _T("DE") )
        bankTooltip = LoadResourceString(IDS_TOOLTIP_IBAN_BANK_MISSING);
    else
        bankTooltip = LoadResourceString(IDS_TOOLTIP_IBAN_NOT_GERMAN);
    this->toolTip.UpdateTipText( bankTooltip, this->GetDlgItem( IDC_EDIT_IBAN ) );
    if( lookupResult )
    {
        this->SetDlgItemText( IDC_EDIT_BIC, lookupResult.bic );
        this->autoFilledBic = lookupResult.bic;
    }
    else
    {
        CString currentBic;
        this->GetDlgItemText( IDC_EDIT_BIC, currentBic );
        if( not this->autoFilledBic.IsEmpty() && currentBic == this->autoFilledBic )
            this->SetDlgItemText( IDC_EDIT_BIC, _T( "" ) );
        this->autoFilledBic.Empty();
    }
    this->ScheduleQrCodeUpdate();
}

void EPC_QRDlg::OnInputChanged()
{
    this->ScheduleQrCodeUpdate();
}

void EPC_QRDlg::OnInputTabChanged( NMHDR*, LRESULT* result )
{
    this->UpdateInputTab();
    this->UpdateQrCode();
    *result = 0;
}

HBRUSH EPC_QRDlg::OnCtlColor( CDC* dc, CWnd* wnd, UINT controlColor )
{
    if( controlColor == CTLCOLOR_STATIC && wnd != nullptr )
    {
        switch( wnd->GetDlgCtrlID() )
        {
            case IDC_STATIC_RECENT_ACCOUNTS:
            case IDC_STATIC_NAME:
            case IDC_STATIC_IBAN:
            case IDC_STATIC_BIC:
            case IDC_STATIC_AMOUNT:
            case IDC_STATIC_REF:
            case IDC_STATIC_PURPOSE:
            case IDC_STATIC_TEXT_INPUT:
                dc->SetBkMode( TRANSPARENT );
                return reinterpret_cast<HBRUSH>( ::GetStockObject( HOLLOW_BRUSH ) );
        }
    }
    return CDialogEx::OnCtlColor( dc, wnd, controlColor );
}

void EPC_QRDlg::UpdateInputTab()
{
    bool showSepa = this->GetActiveRegister() == InputTab::sepa;
    constexpr UINT sepaControlIds[] = {
        IDC_STATIC_RECENT_ACCOUNTS, IDC_BTN_RECENT_ACCOUNTS,
        IDC_STATIC_NAME, IDC_EDIT_NAME, IDC_STATIC_IBAN, IDC_EDIT_IBAN,
        IDC_STATIC_BIC, IDC_EDIT_BIC, IDC_STATIC_AMOUNT, IDC_EDIT_AMOUNT,
        IDC_STATIC_REF, IDC_EDIT_REF, IDC_STATIC_PURPOSE, IDC_EDIT_PURPOSE,
        IDC_BTN_UPDATE_BIC_DATABASE
    };
    for( UINT controlId : sepaControlIds )
        this->GetDlgItem( controlId )->ShowWindow( showSepa ? SW_SHOW : SW_HIDE );
    this->GetDlgItem( IDC_STATIC_TEXT_INPUT )->ShowWindow( showSepa ? SW_HIDE : SW_SHOW );
    this->GetDlgItem( IDC_EDIT_TEXT_INPUT )->ShowWindow( showSepa ? SW_HIDE : SW_SHOW );
}

void EPC_QRDlg::ScheduleQrCodeUpdate()
{
    this->KillTimer( qrUpdateTimerId );
    if( this->SetTimer( qrUpdateTimerId, qrUpdateDelayMs, nullptr ) == 0 )
        this->UpdateQrCode();
}

void EPC_QRDlg::OnTimer( UINT_PTR timerId )
{
    if( timerId == qrUpdateTimerId )
    {
        this->KillTimer( qrUpdateTimerId );
        this->UpdateQrCode();
        return;
    }
    CDialogEx::OnTimer( timerId );
}

EPC_QRDlg::InputTab EPC_QRDlg::GetActiveRegister()
{
	int selectedIndex = this->inputTabs.GetCurSel();
	if(selectedIndex == static_cast<int>(InputTab::sepa))
		return InputTab::sepa;
	else if(selectedIndex == static_cast<int>(InputTab::text))
		return InputTab::text;

	ASSERT( !"Unexpected tab index in GetActiveRegister" );
	return InputTab::sepa; // Fallback, falls ein ungültiger Index zurückgegeben wird
}

void EPC_QRDlg::UpdateQrCode()
{
	this->KillTimer( qrUpdateTimerId );

	if( this->GetActiveRegister() == InputTab::sepa )
		this->UpdateSepaQrCode();
	else if( this->GetActiveRegister() == InputTab::text )
		this->UpdateTextQrCode();
	else
		ASSERT( !"Unexpected input tab in UpdateQrCode" );
}

void EPC_QRDlg::UpdateTextQrCode()
{
	CString text;
	this->GetDlgItemText( IDC_EDIT_TEXT_INPUT, text );
	if( text.IsEmpty() )
		return this->ClearQrCode();

	this->DisplayQrCode( EPCString{ text } );
}

void EPC_QRDlg::UpdateSepaQrCode()
{
	CString iban, reference, purpose;
	this->GetDlgItemText( IDC_EDIT_IBAN, iban );
	this->GetDlgItemText( IDC_EDIT_REF, reference );
	this->GetDlgItemText( IDC_EDIT_PURPOSE, purpose );

	auto insertAsterix = [](CString const & labelin )->CString
	{
		auto label = labelin;
		if( label.Right( 1 ) == _T(":") )
			label.Insert( label.GetLength() - 1, _T(" *") ); // Aus "BIC:" wird "BIC *:"
		else
			label += _T(" *");                                // Fallback, falls kein Doppelpunkt am Ende steht
		return label;
	};

	bool hasRef     = not reference.Trim().IsEmpty();
	bool hasPurpose = not purpose.Trim().IsEmpty();
	this->GetDlgItem( IDC_EDIT_PURPOSE )->EnableWindow( not hasRef );
	this->GetDlgItem( IDC_EDIT_REF)->EnableWindow( not hasPurpose );

	auto spec = FindSepaSpecIndex( iban );
	if( not spec.valid() )
		return this->ClearQrCode();
	if( spec.bicRequired )
	{
		this->SetDlgItemText( IDC_STATIC_BIC, insertAsterix( this->baseBicLabel ) );
		static_cast<CEdit*>( this->GetDlgItem( IDC_EDIT_BIC ) )->SetCueBanner( _T("Pflichtfeld") );
	}
	else
	{
		static_cast<CEdit*>( this->GetDlgItem( IDC_EDIT_BIC ) )->SetCueBanner( _T("Optional (Pflicht außerhalb EWR)") );
		this->SetDlgItemText( IDC_STATIC_BIC, this->baseBicLabel );
	}

	if( decltype(auto) amount = this->amountEdit.GetAmount(); not amount || amount.IsEmpty() )
		return this->ClearQrCode();

	auto payload = this->GenerateEPCString();
	if( not payload )
		return this->ClearQrCode();

	this->DisplayQrCode( payload );
}

void EPC_QRDlg::DisplayQrCode( EPCString const& payload )
{
	if( payload == this->lastEpcPayload )
		return;

	this->lastEpcPayload = payload;
	this->GenerateQr( payload );
	this->qrCodeCtrl.ShowWindow( SW_SHOW );
	this->GetDlgItem( IDC_BTN_TOCLIPBOARD )->EnableWindow( TRUE );
}

void EPC_QRDlg::ClearQrCode()
{
	this->lastEpcPayload.Empty();
	this->qrCodeCtrl.ShowWindow( SW_HIDE );
	this->GetDlgItem( IDC_BTN_TOCLIPBOARD )->EnableWindow( FALSE );
}
