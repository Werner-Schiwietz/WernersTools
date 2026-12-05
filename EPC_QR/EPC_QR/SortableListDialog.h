#pragma once

#include <afxdialogex.h>
#include <afxcmn.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

class SortableListDialog : public CDialogEx
{
public:
	using ApplyHandler = std::function<void( std::optional<std::size_t>, std::vector<std::size_t> const& )>;

	explicit SortableListDialog( CString title, CWnd* parent = nullptr );
	virtual ~SortableListDialog() override;

	void AddColumn( CString caption, int width );
	void AddRow( std::size_t key, std::vector<CString> values );
	void ResetRows();
	void SetInitialSelectedKey( std::size_t key );
	bool ShowDropdown( CWnd* anchor, ApplyHandler handler );

protected:
	virtual void DoDataExchange( CDataExchange* dataExchange ) override;
	virtual BOOL OnInitDialog() override;
	virtual void OnOK() override;
	virtual void OnCancel() override;

	afx_msg void OnActivate( UINT state, CWnd* otherWindow, BOOL minimized );
	afx_msg void OnColumnClick( NMHDR* notification, LRESULT* result );
	afx_msg void OnItemChanged( NMHDR* notification, LRESULT* result );
	afx_msg void OnDelete();
	afx_msg void OnDoubleClick( NMHDR* notification, LRESULT* result );
	DECLARE_MESSAGE_MAP()

private:
	struct Column
	{
		CString caption;
		int width{};
	};

	struct Row
	{
		std::size_t key{};
		std::vector<CString> values;
	};

	void RebuildList();
	void ResizeToContent( CRect const& workArea );
	void UpdateActionButtons();
	std::optional<std::size_t> CurrentSelection() const;

	CString title;
	CListCtrl list;
	std::vector<Column> columns;
	std::vector<Row> rows;
	std::vector<std::size_t> deletedKeys;
	std::optional<std::size_t> initialSelectedKey;
	ApplyHandler applyHandler;
	CWnd* parentWindow{};
	CWnd* anchorWindow{};
	int initialClientWidth{};
	int sortColumn{ -1 };
	bool sortAscending{ true };
	bool applyInitialSelection{ true };
};
