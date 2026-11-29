#pragma once

#include <vector>

enum class AccountInfoError
{
	success,
	executablePath,
	executableDirectory,
	executablePathTooLong,
	localAppData,
	noStorage,
	openFile,
	invalidFileSize,
	readFile,
	decryptData,
	invalidDataFormat,
	tooManyAccounts,
	dataTooLong,
	encryptData,
	createTemporaryFile,
	openTemporaryFile,
	writeFile,
	updateFile,
	unknown
};

inline bool Success( AccountInfoError value ) { return value == AccountInfoError::success; }
UINT GetResourceId( AccountInfoError value );

struct AccountInfo
{
	CString name;
	CString iban;
	CString bic;
	CString amount;
	CString purpose;

	bool operator==( AccountInfo const& ) const = default;
};

struct AccountInfoLoadResult
{
	AccountInfoError error{AccountInfoError::unknown};
	DWORD errorDetail{};
	std::vector<AccountInfo> accounts;

	explicit operator bool() const noexcept { return Success(this->error); }
};

struct AccountInfoSaveResult
{
	AccountInfoError error{AccountInfoError::unknown};
	DWORD errorDetail{};

	explicit operator bool() const noexcept { return Success(this->error); }
};

class AccountInfoStore
{
public:
	static constexpr std::size_t MaxRecentAccounts = 5;

	static AccountInfoLoadResult Load();
	static AccountInfoSaveResult Save( std::vector<AccountInfo> const& accounts );
};
