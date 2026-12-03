#include "pch.h"
#include "amountEdit.h"

#include "boolguard.h"

#include <algorithm>
#include <string_view>

namespace
{
    std::wstring_view SeparatorView( AmountEditDetail::Separator const& separator )
    {
        return separator.data();
    }

    bool MatchesAt( CString const& text, int position, AmountEditDetail::Separator const& separator )
    {
        auto value = SeparatorView( separator );
        if( value.empty() || position < 0 || position > text.GetLength() ||
            value.size() > static_cast<std::size_t>( text.GetLength() - position ) )
            return false;

        std::wstring_view textView( text.GetString(), static_cast<std::size_t>( text.GetLength() ) );
        return textView.substr( position, value.size() ) == value;
    }

    struct AmountParts
    {
        CString intPart;
        CString fracPart;
        bool hasDecimal = false;
    };

    AmountParts ParseAmountInput( CString const& raw, AmountEditDetail::Separator const& decSep,
                                  AmountEditDetail::Separator const& thouSep )
    {
        AmountParts amount;
        for( int i = 0; i < raw.GetLength(); )
        {
            wchar_t ch = raw[i];
            if( ch >= L'0' && ch <= L'9' )
            {
                if( not amount.hasDecimal )
                {
                    if( amount.intPart.GetLength() < 9 )
                        amount.intPart += ch;
                }
                else if( amount.fracPart.GetLength() < 2 )
                {
                    amount.fracPart += ch;
                }
                ++i;
            }
            else if( not amount.hasDecimal && MatchesAt( raw, i, decSep ) )
            {
                amount.hasDecimal = true;
                i += static_cast<int>( SeparatorView( decSep ).size() );
            }
            else if( not amount.hasDecimal && MatchesAt( raw, i, thouSep ) )
            {
                i += static_cast<int>( SeparatorView( thouSep ).size() );
            }
            else if( not amount.hasDecimal && ( ch == L'.' || ch == L',' ) )
            {
                amount.hasDecimal = true;
                ++i;
            }
            else
            {
                ++i;
            }
        }

        while( amount.intPart.GetLength() > 1 && amount.intPart[0] == L'0' )
            amount.intPart.Delete( 0 );

        if( amount.intPart.IsEmpty() && amount.hasDecimal )
            amount.intPart = L"0";

        return amount;
    }

    bool IsValidSeparator( AmountEditDetail::Separator const& separator )
    {
        auto value = SeparatorView( separator );
        if( value.empty() )
            return false;
        for( wchar_t ch : value )
        {
            if( ch >= L'0' && ch <= L'9' )
                return false;
        }
        return true;
    }
}

BEGIN_MESSAGE_MAP( AmountEdit, CEdit )
    ON_WM_CHAR()
    ON_WM_KEYDOWN()
    ON_MESSAGE( WM_PASTE, &AmountEdit::OnPaste )
END_MESSAGE_MAP()

AmountEdit::AmountEdit()
    : decSep{ L',', L'\0' }
    , thouSep{ L'.', L'\0' }
{
    AmountEditDetail::Separator decimalSeparator{};
    AmountEditDetail::Separator thousandSeparator{};
    if( GetLocaleInfoEx( LOCALE_NAME_USER_DEFAULT, LOCALE_SDECIMAL, decimalSeparator.data(),
                         static_cast<int>( decimalSeparator.size() ) ) > 0 && IsValidSeparator( decimalSeparator ) )
        this->decSep = decimalSeparator;
    if( GetLocaleInfoEx( LOCALE_NAME_USER_DEFAULT, LOCALE_STHOUSAND, thousandSeparator.data(),
                         static_cast<int>( thousandSeparator.size() ) ) > 0 && IsValidSeparator( thousandSeparator ) )
        this->thouSep = thousandSeparator;

    if( SeparatorView( this->thouSep ) == SeparatorView( this->decSep ) )
        this->thouSep = SeparatorView( this->decSep ) == L"."
            ? AmountEditDetail::Separator{ L',', L'\0' }
            : AmountEditDetail::Separator{ L'.', L'\0' };
}


CEuroAmount AmountEdit::GetAmount() const
{
    CString text;
    this->GetWindowText( text );
    return CEuroAmount( text );
}

void AmountEdit::SetAmount( const CEuroAmount& amount )
{
    this->SetWindowText( amount.FormatForDisplay() );
}

CString AmountEdit::FormatLive( const CString& raw ) const
{
    auto amount = ParseAmountInput( raw, this->decSep, this->thouSep );

    // Tausendertrennzeichen von rechts in 3er-Blöcken einfügen
    CString groupedInt;
    int len = amount.intPart.GetLength();
    for( int i = 0; i < len; ++i )
    {
        if( i > 0 && ( ( len - i ) % 3 ) == 0 && not SeparatorView( this->thouSep ).empty() )
            groupedInt += CString( this->thouSep.data(), static_cast<int>( SeparatorView( this->thouSep ).size() ) );
        groupedInt += amount.intPart[i];
    }

    if( amount.hasDecimal )
        return groupedInt + CString( this->decSep.data(), static_cast<int>( SeparatorView( this->decSep ).size() ) ) + amount.fracPart;

    return groupedInt;
}

void AmountEdit::ReformatKeepCaret()
{
    static bool bInReformat = false;
	auto alreadyInReformat = boolGuard{bInReformat};// verhindert Rekursion, falls SetWindowText() OnChar() auslöst. solange das objekt lebt wird das rekusive betreten dieser funktion verhindert
    if( alreadyInReformat ) return;

    CString oldText;
    this->GetWindowText( oldText );

    int selStart = 0, selEnd = 0;
    this->GetSel( selStart, selEnd );

    // Relevante Zeichen (Ziffern + Dezimaltrenner) vor dem Cursor zählen
    int significantBeforeCaret = 0;
    bool seenDecBeforeCaret = false;
    bool seenNonZeroBeforeCaret = false;

    if( MatchesAt( oldText, 0, this->decSep ) && selStart > 0 )
        significantBeforeCaret = 1;

    for( int i = 0; i < selStart && i < oldText.GetLength(); )
    {
        wchar_t ch = oldText[i];
        if( ch >= L'0' && ch <= L'9' )
        {
            bool isStrippedLeadingZero = ( ch == L'0' && not seenNonZeroBeforeCaret && not seenDecBeforeCaret &&
                                           ( i + 1 < oldText.GetLength() ) &&
                                           ( oldText[i + 1] >= L'0' && oldText[i + 1] <= L'9' ) );
            if( not isStrippedLeadingZero )
            {
                ++significantBeforeCaret;
                if( ch != L'0' )
                    seenNonZeroBeforeCaret = true;
            }
            ++i;
        }
        else if( not seenDecBeforeCaret && MatchesAt( oldText, i, this->decSep ) )
        {
            ++significantBeforeCaret;
            seenDecBeforeCaret = true;
            i += static_cast<int>( SeparatorView( this->decSep ).size() );
        }
        else if( MatchesAt( oldText, i, this->thouSep ) )
        {
            i += static_cast<int>( SeparatorView( this->thouSep ).size() );
        }
        else if( not seenDecBeforeCaret && ( oldText[i] == L'.' || oldText[i] == L',' ) )
        {
            ++significantBeforeCaret;
            seenDecBeforeCaret = true;
            ++i;
        }
        else
        {
            ++i;
        }
    }

    CString newText = this->FormatLive( oldText );
    if( newText == oldText )
        return;

    // Neue Cursor-Position anhand der gezählten relevanten Zeichen finden
    int newCaretPos = 0;
    int counted = 0;
    bool seenDecInNew = false;

    while( newCaretPos < newText.GetLength() && counted < significantBeforeCaret )
    {
        wchar_t ch = newText[newCaretPos];
        if( ch >= L'0' && ch <= L'9' )
        {
            ++counted;
            ++newCaretPos;
        }
        else if( not seenDecInNew && MatchesAt( newText, newCaretPos, this->decSep ) )
        {
            ++counted;
            seenDecInNew = true;
            newCaretPos += static_cast<int>( SeparatorView( this->decSep ).size() );
        }
        else if( MatchesAt( newText, newCaretPos, this->thouSep ) )
        {
            newCaretPos += static_cast<int>( SeparatorView( this->thouSep ).size() );
        }
        else
        {
            ++newCaretPos;
        }
    }

    this->SetWindowText( newText );
    this->SetSel( newCaretPos, newCaretPos );
}

void AmountEdit::OnChar( UINT const ch, UINT const repCnt, UINT const flags )
{
    if( ch < 32 )
    {
        if( ch == VK_BACK )
        {
            int selStart = 0, selEnd = 0;
            this->GetSel( selStart, selEnd );

            if( selStart == selEnd )
            {
                CString text;
                this->GetWindowText( text );
                int decStart = selStart - static_cast<int>( SeparatorView( this->decSep ).size() );
                int thouStart = selStart - static_cast<int>( SeparatorView( this->thouSep ).size() );
                if( decStart >= 0 && MatchesAt( text, decStart, this->decSep ) )
                    this->SetSel( decStart, selStart );
                else if( thouStart > 0 && MatchesAt( text, thouStart, this->thouSep ) )
                    this->SetSel( thouStart - 1, selStart );
            }
        }

        CEdit::OnChar( ch, repCnt, flags );
        if( ch == VK_BACK )
            this->ReformatKeepCaret();
        return;
    }

    wchar_t inputCh = static_cast<wchar_t>( ch );
    bool isDigit = inputCh >= L'0' && inputCh <= L'9';
    bool isDec = inputCh == L'.' || inputCh == L',';
    if( not isDigit && not isDec )
        return;

    if( isDec )
    {
        CString text;
        this->GetWindowText( text );
        int selStart = 0, selEnd = 0;
        this->GetSel( selStart, selEnd );

        int existingDec = text.Find( this->decSep.data() );
        bool existingDecSelected = existingDec >= selStart &&
            existingDec + static_cast<int>( SeparatorView( this->decSep ).size() ) <= selEnd;
        if( existingDec >= 0 && not existingDecSelected )
            return;

        this->ReplaceSel( this->decSep.data() );
        this->ReformatKeepCaret();
        return;
    }

    CEdit::OnChar( ch, repCnt, flags );
    this->ReformatKeepCaret();
}

void AmountEdit::OnKeyDown( UINT const ch, UINT const repCnt, UINT const flags )
{
    if( ch == VK_DELETE )
    {
        int selStart = 0, selEnd = 0;
        this->GetSel( selStart, selEnd );

        CString text;
        this->GetWindowText( text );
        if( selStart == selEnd )
        {
            if( MatchesAt( text, selStart, this->decSep ) )
                this->SetSel( selStart, selStart + static_cast<int>( SeparatorView( this->decSep ).size() ) );
            else if( MatchesAt( text, selStart, this->thouSep ) )
                this->SetSel( selStart, std::min( selStart + static_cast<int>( SeparatorView( this->thouSep ).size() ) + 1, text.GetLength() ) );
        }

        CEdit::OnKeyDown( ch, repCnt, flags );
        this->ReformatKeepCaret();
        return;
    }

    CEdit::OnKeyDown( ch, repCnt, flags );
}

LRESULT AmountEdit::OnPaste( WPARAM const wParam, LPARAM const lParam )
{
    LRESULT result = this->DefWindowProc( WM_PASTE, wParam, lParam );
    this->ReformatKeepCaret();
    return result;
}
