#include "pch.h"
#include "SortableListDialog.h"
#include "resource.h"

#include <algorithm>
#include <utility>

SortableListDialog::SortableListDialog( CString title, CWnd* parent )
	: CDialogEx( IDD_SORTABLE_LIST_DIALOG, parent ), title( std::move( title ) ), parentWindow( parent )
{
}

SortableListDialog::~SortableListDialog()
{
	if( this->GetSafeHwnd() != nullptr )
		this->DestroyWindow();
}

void SortableListDialog::AddColumn( CString caption, int width )
{
	this->columns.push_back( { std::move( caption ), width } );
}

void SortableListDialog::AddRow( std::size_t key, std::vector<CString> values )
{
	ASSERT( not values.empty() && values.size() == this->columns.size() );
	if( values.empty() || values.size() != this->columns.size() )
		return;

	this->rows.push_back( { key, std::move( values ) } );
}

void SortableListDialog::ResetRows()
{
	this->rows.clear();
	this->deletedKeys.clear();
	this->initialSelectedKey.reset();
	this->sortColumn = -1;
	this->sortAscending = true;
	this->applyInitialSelection = true;
	if( this->GetSafeHwnd() != nullptr )
		this->RebuildList();
}

bool SortableListDialog::ShowDropdown( CWnd* anchor, ApplyHandler handler )
{
	if( anchor == nullptr || anchor->GetSafeHwnd() == nullptr )
		return false;

	if( this->GetSafeHwnd() == nullptr && not this->Create( IDD_SORTABLE_LIST_DIALOG, this->parentWindow ) )
		return false;

	this->anchorWindow = anchor;

	this->applyHandler = std::move( handler );
	this->RebuildList();
	this->UpdateActionButtons();

	CRect anchorRect;
	anchor->GetWindowRect( &anchorRect );
	MONITORINFO monitorInfo{ sizeof( monitorInfo ) };
	HMONITOR monitor = MonitorFromWindow( anchor->GetSafeHwnd(), MONITOR_DEFAULTTONEAREST );
	bool hasMonitorInfo = monitor != nullptr && GetMonitorInfo( monitor, &monitorInfo );
	if( hasMonitorInfo )
		this->ResizeToContent( monitorInfo.rcWork );

	CRect popupRect;
	this->GetWindowRect( &popupRect );
	int x = anchorRect.left;
	int y = anchorRect.bottom;
	if( hasMonitorInfo )
	{
		if( x + popupRect.Width() > monitorInfo.rcWork.right )
			x = ( std::max )( monitorInfo.rcWork.left, monitorInfo.rcWork.right - popupRect.Width() );
		if( y + popupRect.Height() > monitorInfo.rcWork.bottom &&
			anchorRect.top - popupRect.Height() >= monitorInfo.rcWork.top )
			y = anchorRect.top - popupRect.Height();
	}

	this->SetWindowPos( &wndTop, x, y, 0, 0, SWP_NOSIZE );
	this->ShowWindow( SW_SHOW );
	this->SetActiveWindow();
	this->list.SetFocus();
	return true;
}

void SortableListDialog::SetInitialSelectedKey( std::size_t key )
{
	this->initialSelectedKey = key;
}

void SortableListDialog::DoDataExchange( CDataExchange* dataExchange )
{
	CDialogEx::DoDataExchange( dataExchange );
	DDX_Control( dataExchange, IDC_SORTABLE_LIST, this->list );
}

BEGIN_MESSAGE_MAP( SortableListDialog, CDialogEx )
	ON_WM_ACTIVATE()
	ON_NOTIFY( LVN_COLUMNCLICK, IDC_SORTABLE_LIST, &SortableListDialog::OnColumnClick )
	ON_NOTIFY( LVN_ITEMCHANGED, IDC_SORTABLE_LIST, &SortableListDialog::OnItemChanged )
	ON_NOTIFY( NM_DBLCLK, IDC_SORTABLE_LIST, &SortableListDialog::OnDoubleClick )
	ON_BN_CLICKED( IDC_SORTABLE_DELETE, &SortableListDialog::OnDelete )
END_MESSAGE_MAP()

BOOL SortableListDialog::OnInitDialog()
{
	CDialogEx::OnInitDialog();
	if( not this->title.IsEmpty() )
		this->SetWindowText( this->title );

	this->list.SetExtendedStyle( this->list.GetExtendedStyle() |
		LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER );
	for( std::size_t column = 0; column < this->columns.size(); ++column )
		this->list.InsertColumn( static_cast<int>( column ), this->columns[column].caption,
			LVCFMT_LEFT, this->columns[column].width );

	this->RebuildList();
	this->UpdateActionButtons();
	return TRUE;
}

void SortableListDialog::OnOK()
{
	auto selectedKey = this->CurrentSelection();
	if( not selectedKey && this->deletedKeys.empty() )
		return;

	if( this->applyHandler )
		this->applyHandler( selectedKey, this->deletedKeys );
	this->ShowWindow( SW_HIDE );
}

void SortableListDialog::OnCancel()
{
	this->ShowWindow( SW_HIDE );
}

void SortableListDialog::OnActivate( UINT state, CWnd* otherWindow, BOOL minimized )
{
	CDialogEx::OnActivate( state, otherWindow, minimized );
	if( state == WA_INACTIVE )
	{
		if( this->anchorWindow != nullptr && this->anchorWindow->GetSafeHwnd() )
		{
			if( otherWindow == this->anchorWindow )
				return;//hier kommen wir nie rein, weil otherWindow der dialog ist, nicht der button
			else
			{
				CPoint cursorPos;
				CRect anchorRect;
				this->anchorWindow->GetWindowRect(&anchorRect);
				if( GetCursorPos( &cursorPos ) && anchorRect.PtInRect( cursorPos ) )
					return;
			}
		}
		this->ShowWindow( SW_HIDE );
	}
}

void SortableListDialog::OnColumnClick( NMHDR* notification, LRESULT* result )
{
	auto* columnClick = reinterpret_cast<NMLISTVIEW*>( notification );
	if( this->sortColumn == columnClick->iSubItem )
		this->sortAscending = not this->sortAscending;
	else
	{
		this->sortColumn = columnClick->iSubItem;
		this->sortAscending = true;
	}

	std::stable_sort( this->rows.begin(), this->rows.end(), [this]( Row const& left, Row const& right )
	{
		int comparison = left.values[this->sortColumn].CompareNoCase( right.values[this->sortColumn] );
		if( comparison == 0 )
			comparison = left.values[this->sortColumn].Compare( right.values[this->sortColumn] );
		return this->sortAscending ? comparison < 0 : comparison > 0;
	} );
	this->RebuildList();
	if( CHeaderCtrl* header = this->list.GetHeaderCtrl(); header != nullptr )
	{
		for( int column = 0; column < header->GetItemCount(); ++column )
		{
			HDITEM item{};
			item.mask = HDI_FORMAT;
			if( header->GetItem( column, &item ) )
			{
				item.fmt &= ~( HDF_SORTUP | HDF_SORTDOWN );
				if( column == this->sortColumn )
					item.fmt |= this->sortAscending ? HDF_SORTUP : HDF_SORTDOWN;
				header->SetItem( column, &item );
			}
		}
	}
	this->UpdateActionButtons();
	*result = 0;
}

void SortableListDialog::OnItemChanged( NMHDR*, LRESULT* result )
{
	this->UpdateActionButtons();
	*result = 0;
}

void SortableListDialog::OnDelete()
{
	auto key = this->CurrentSelection();
	if( not key )
		return;

	auto row = std::find_if( this->rows.begin(), this->rows.end(), [key]( Row const& candidate )
	{
		return candidate.key == *key;
	} );
	if( row == this->rows.end() )
		return;

	this->deletedKeys.push_back( row->key );
	this->rows.erase( row );
	this->RebuildList();
	this->UpdateActionButtons();
}

void SortableListDialog::OnDoubleClick( NMHDR*, LRESULT* result )
{
	if( this->CurrentSelection() )
		this->OnOK();
	*result = 0;
}

void SortableListDialog::RebuildList()
{
	this->list.DeleteAllItems();
	for( std::size_t rowIndex = 0; rowIndex < this->rows.size(); ++rowIndex )
	{
		Row const& row = this->rows[rowIndex];
		int itemIndex = this->list.InsertItem( static_cast<int>( rowIndex ), row.values.front() );
		for( std::size_t column = 1; column < row.values.size(); ++column )
			this->list.SetItemText( itemIndex, static_cast<int>( column ), row.values[column] );
		this->list.SetItemData( itemIndex, static_cast<DWORD_PTR>( row.key ) );

		if( this->applyInitialSelection && this->initialSelectedKey == row.key )
		{
			this->list.SetItemState( itemIndex, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED );
			this->list.EnsureVisible( itemIndex, FALSE );
		}
	}
	this->applyInitialSelection = false;
}

void SortableListDialog::ResizeToContent( CRect const& workArea )
{
	int totalColumnWidth = 0;
	for( std::size_t column = 0; column < this->columns.size(); ++column )
	{
		int width = this->list.GetStringWidth( this->columns[column].caption );
		for( Row const& row : this->rows )
			width = ( std::max )( width, this->list.GetStringWidth( row.values[column] ) );
		width += 24;
		this->list.SetColumnWidth( static_cast<int>( column ), width );
		totalColumnWidth += width;
	}

	CRect windowRect;
	CRect clientRect;
	CRect listRect;
	this->GetWindowRect( &windowRect );
	this->GetClientRect( &clientRect );
	this->list.GetWindowRect( &listRect );
	this->ScreenToClient( &listRect );

	if( this->initialClientWidth == 0 )
		this->initialClientWidth = clientRect.Width();

	int frameWidth = windowRect.Width() - clientRect.Width();
	int maxClientWidth = ( std::max )( 1, workArea.Width() - frameWidth - 16 );
	int rightMargin = clientRect.right - listRect.right;
	int requiredClientWidth = listRect.left + totalColumnWidth + rightMargin;
	int targetClientWidth = ( std::min )( maxClientWidth,
		( std::max )( this->initialClientWidth, requiredClientWidth ) );
	int widthIncrease = targetClientWidth - clientRect.Width();
	if( widthIncrease == 0 )
		return;

	this->SetWindowPos( nullptr, 0, 0, windowRect.Width() + widthIncrease, windowRect.Height(),
		SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE );
	this->list.SetWindowPos( nullptr, 0, 0, listRect.Width() + widthIncrease, listRect.Height(),
		SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE );

	int const buttonIds[] = { IDOK, IDC_SORTABLE_DELETE, IDCANCEL };
	for( int buttonId : buttonIds )
	{
		if( CWnd* button = this->GetDlgItem( buttonId ); button != nullptr )
		{
			CRect buttonRect;
			button->GetWindowRect( &buttonRect );
			this->ScreenToClient( &buttonRect );
			button->SetWindowPos( nullptr, buttonRect.left + widthIncrease, buttonRect.top, 0, 0,
				SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE );
		}
	}
}

void SortableListDialog::UpdateActionButtons()
{
	bool hasSelection = this->CurrentSelection().has_value();
	if( CWnd* applyButton = this->GetDlgItem( IDOK ); applyButton != nullptr )
		applyButton->EnableWindow( hasSelection || not this->deletedKeys.empty() );
	if( CWnd* deleteButton = this->GetDlgItem( IDC_SORTABLE_DELETE ); deleteButton != nullptr )
		deleteButton->EnableWindow( hasSelection );
}

std::optional<std::size_t> SortableListDialog::CurrentSelection() const
{
	int itemIndex = this->list.GetNextItem( -1, LVNI_SELECTED );
	if( itemIndex < 0 )
		return std::nullopt;
	return static_cast<std::size_t>( this->list.GetItemData( itemIndex ) );
}
