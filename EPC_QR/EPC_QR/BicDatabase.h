#pragma once

#include <cstddef>

enum class BicDatabaseError
{
	success,
	executablePath,
	executablePathTooLong,
	executableDirectory,
	localAppData,
	noDatabaseStorage,
	invalidBundesbankCsv,
	incompleteBundesbankData,
	httpsSession,
	bundesbankConnection,
	httpsRequest,
	bundesbankRequest,
	queryHttpStatus,
	httpStatus,
	readResponse,
	responseTooLarge,
	incompleteResponse,
	csvNotFound,
	invalidCsvLink,
	invalidCsvPath,
	invalidCsvPathEncoding,
	createTemporaryFile,
	openTemporaryFile,
	writeDatabase,
	updateDatabase,
	openDatabase,
	invalidDatabaseSize,
	readDatabase,
	invalidDatabaseRecord,
	incompleteDatabase,
	unknown
};

inline bool Success( BicDatabaseError value ) { return value == BicDatabaseError::success; }
UINT GetResourceId( BicDatabaseError value );

struct BicDatabaseLoadResult
{
	BicDatabaseError error{BicDatabaseError::success};
	DWORD errorDetail{};

	explicit operator bool() const noexcept { return Success(this->error); }
};

struct BicDatabaseUpdateResult
{
	BicDatabaseError error{BicDatabaseError::success};
	DWORD errorDetail{};
	std::size_t updatedCount{};

	explicit operator bool() const noexcept { return Success(this->error); }
};

struct BicLookupResult
{
	bool success{};
	CString bic;
	CString bankName;

	explicit operator bool() const noexcept { return this->success; }
};

class BicDatabase
{
public:
	static BicDatabaseLoadResult Load();
	static BicDatabaseUpdateResult UpdateFromInternet();
	static BicLookupResult FindGermanIbanBic( CString const& iban );
};
