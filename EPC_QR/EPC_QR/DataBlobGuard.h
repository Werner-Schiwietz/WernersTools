#pragma once

#include <wincrypt.h>

class DataBlobGuard
{
public:
	DATA_BLOB blob{};

	DataBlobGuard() noexcept = default;
	explicit DataBlobGuard( DATA_BLOB& value ) noexcept;
	~DataBlobGuard();

	DataBlobGuard( DataBlobGuard const& other ) noexcept;
	DataBlobGuard& operator=( DataBlobGuard const& other ) noexcept;
	DataBlobGuard( DataBlobGuard&& other ) noexcept;
	DataBlobGuard& operator=( DataBlobGuard&& other ) noexcept;

	void attach( DataBlobGuard&& value ) noexcept;
	void adopt() noexcept;
	DATA_BLOB detach() noexcept; // Leaves a non-owning view in this guard.
	void free() noexcept;

private:
	bool owner{true};
};
