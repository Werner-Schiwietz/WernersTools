#pragma once
#include "GiroCodeCtrl.h"
#include "AccountInfoStore.h"

#include "IbanEdit.h"
#include "AmountEdit.h"

#include "UppercaseEdit.h"
#include "SortableListDialog.h"

#include <optional>
#include <afxcmn.h>

class EPC_QRDlg : public CDialogEx
{
public:
    EPC_QRDlg( CWnd* parent = nullptr );

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_EPC_QR_DIALOG };
#endif

protected:
    virtual void DoDataExchange( CDataExchange* pDX ) override;
    virtual BOOL OnInitDialog() override;
    virtual BOOL PreTranslateMessage( MSG* msg ) override;
    virtual void OnOK() override {}
    virtual void OnCancel() override;

    afx_msg void OnClose();

    afx_msg void OnSysCommand( UINT id, LPARAM lParam );
    afx_msg void OnPaint();
    afx_msg HCURSOR OnQueryDragIcon();
	afx_msg void OnToClipboard();
	afx_msg void OnUpdateBicDatabase();
	afx_msg void OnIbanChanged();
	afx_msg void OnManageRecentAccounts();
	afx_msg void OnInputChanged();
	afx_msg void OnInputTabChanged( NMHDR* header, LRESULT* result );
	afx_msg HBRUSH OnCtlColor( CDC* dc, CWnd* wnd, UINT controlColor );
	afx_msg void OnTimer( UINT_PTR timerId );
	afx_msg void OnContextMenu( CWnd* wnd, CPoint point );
	DECLARE_MESSAGE_MAP()

private:
	enum class InputTab : int
	{
		sepa = 0,
		text = 1
	};
	InputTab							GetActiveRegister();
	void                                UpdateInputTab();
	void								ScheduleQrCodeUpdate();
	void								UpdateQrCode();
	void                                UpdateSepaQrCode();
	void                                UpdateTextQrCode();
	void                                DisplayQrCode( EPCString const& payload );
	void                                ClearQrCode();
	void                                SaveAccountInfoIfChanged();
	void                                UpdateRecentAccountsCombo( AccountInfo const* selectedAccount = nullptr );
	void                                ApplyRecentAccountChanges( std::optional<std::size_t> selectedKey,
															  std::vector<std::size_t> const& deletedKeys );
	void								GenerateQr(EPCString const & EPCString);
	EPCString							GenerateEPCString();

private:
	HICON			icon;
	GiroCodeCtrl	qrCodeCtrl;
	CTabCtrl        inputTabs;
	IbanEdit		ibanEdit;
	UppercaseEdit	bicEdit;
	AmountEdit		amountEdit;
	CString			baseBicLabel;
private:
	CString			lastEpcPayload;
	CToolTipCtrl	toolTip;
	CButton         recentAccountsButton;
	std::optional<std::size_t> selectedRecentAccountIndex;
	std::vector<AccountInfo> recentAccounts;
	AccountInfo     initialAccountInfo;
	CString         autoFilledBic;
	SortableListDialog recentAccountsPicker;

};
