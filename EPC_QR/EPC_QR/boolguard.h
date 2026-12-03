#pragma once

/// <summary>
/// A guard to temporarily set a boolean value from false to true and restore it at destruction.
/// operator bool returns true if the guard is active (the value was set from false to true), false if the value was already true and the guard did not change it.
/// </summary>
struct boolGuard
{
	bool*	pvalue{};
	explicit operator bool() const noexcept { return not this->pvalue; }//liefert den initwert zurück

	boolGuard() = default;
	explicit boolGuard( bool& value ) { if(value==false) *(pvalue=&value) = true; }
	~boolGuard() { if( this->pvalue)*pvalue = false; }
};

