#include "pch.h"
#include "AccountInfoStore.h"
#include "resource.h"

UINT GetResourceId( AccountInfoError value )
{
	switch( value )
	{
		case AccountInfoError::executablePath: return IDS_ACCOUNT_ERROR_EXECUTABLE_PATH;
		case AccountInfoError::executableDirectory: return IDS_ACCOUNT_ERROR_EXECUTABLE_DIR;
		case AccountInfoError::executablePathTooLong: return IDS_ACCOUNT_ERROR_PATH_TOO_LONG;
		case AccountInfoError::localAppData: return IDS_ACCOUNT_ERROR_LOCAL_APP_DATA;
		case AccountInfoError::noStorage: return IDS_ACCOUNT_ERROR_NO_STORAGE;
		case AccountInfoError::openFile: return IDS_ACCOUNT_ERROR_OPEN_FILE;
		case AccountInfoError::invalidFileSize: return IDS_ACCOUNT_ERROR_FILE_SIZE;
		case AccountInfoError::readFile: return IDS_ACCOUNT_ERROR_READ_FILE;
		case AccountInfoError::decryptData: return IDS_ACCOUNT_ERROR_DECRYPT_DATA;
		case AccountInfoError::invalidDataFormat: return IDS_ACCOUNT_ERROR_INVALID_DATA;
		case AccountInfoError::tooManyAccounts: return IDS_ACCOUNT_ERROR_TOO_MANY;
		case AccountInfoError::dataTooLong: return IDS_ACCOUNT_ERROR_DATA_TOO_LONG;
		case AccountInfoError::encryptData: return IDS_ACCOUNT_ERROR_ENCRYPT_DATA;
		case AccountInfoError::createTemporaryFile: return IDS_ACCOUNT_ERROR_CREATE_TEMP;
		case AccountInfoError::openTemporaryFile: return IDS_ACCOUNT_ERROR_OPEN_TEMP;
		case AccountInfoError::writeFile: return IDS_ACCOUNT_ERROR_WRITE_FILE;
		case AccountInfoError::updateFile: return IDS_ACCOUNT_ERROR_UPDATE_FILE;
		case AccountInfoError::success: return IDS_ERROR_SUCCESS;
		case AccountInfoError::unknown:
		default: return IDS_ACCOUNT_ERROR_UNKNOWN;
	}
}

#include <wincrypt.h>
#include <shlobj.h>
#include <algorithm>
#include <cstring>
#include <vector>

#pragma comment( lib, "Crypt32.lib" )
#pragma comment( lib, "Shell32.lib" )

namespace
{
	constexpr DWORD previousFileMagic = 0x32514345;
	constexpr DWORD fileMagic = 0x33514345;
	constexpr DWORD maxFileSize = 256 * 1024;
	constexpr wchar_t dataFolderName[] = L"Data";
	constexpr wchar_t dataFileName[] = L"account.dat";
	constexpr wchar_t appDataFolderName[] = L"EPC_QR";

	struct PathResult
	{
		bool success{};
		CString path;
		AccountInfoError error{AccountInfoError::success};
		DWORD errorDetail{};

		explicit operator bool() const noexcept { return this->success; }
	};

	template<typename Result>
	void SetSystemError( Result& result, AccountInfoError error, DWORD code = GetLastError() )
	{
		result.error = error;
		result.errorDetail = code;
	}

	PathResult GetExecutableDirectory()
	{
		PathResult result;
		std::vector<wchar_t> path( MAX_PATH );
		for( ;; )
		{
			DWORD length = GetModuleFileNameW( nullptr, path.data(), static_cast<DWORD>( path.size() ) );
			if( length == 0 )
			{
				SetSystemError( result, AccountInfoError::executablePath );
				return result;
			}
			if( length < path.size() - 1 )
			{
				result.path.SetString( path.data(), static_cast<int>( length ) );
				int separator = result.path.ReverseFind( L'\\' );
				if( separator < 0 )
				{
					result.error = AccountInfoError::executableDirectory;
					return result;
				}
				result.path.Truncate( separator );
				result.success = true;
				return result;
			}
			if( path.size() >= 32768 )
			{
				result.error = AccountInfoError::executablePathTooLong;
				return result;
			}
			path.resize( std::min<std::size_t>( path.size() * 2, 32768 ) );
		}
	}

	bool EnsureWritableDirectory( CString const& directory )
	{
		if( not CreateDirectoryW( directory, nullptr ) && GetLastError() != ERROR_ALREADY_EXISTS )
			return false;

		wchar_t temporary[MAX_PATH]{};
		if( GetTempFileNameW( directory, L"epc", 0, temporary ) == 0 )
			return false;
		return DeleteFileW( temporary ) != FALSE;
	}

	PathResult GetStoragePath()
	{
		PathResult result;
		auto executableDirectory = GetExecutableDirectory();
		if( not executableDirectory )
			return executableDirectory;

		CString portableDirectory = executableDirectory.path + L"\\" + dataFolderName;
		if( EnsureWritableDirectory( portableDirectory ) )
		{
			result.path = portableDirectory + L"\\" + dataFileName;
			result.success = true;
			return result;
		}

		wchar_t localAppData[MAX_PATH]{};
		HRESULT folderResult = SHGetFolderPathW( nullptr, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE,
											 nullptr, SHGFP_TYPE_CURRENT, localAppData );
		if( FAILED( folderResult ) )
		{
			result.error = AccountInfoError::localAppData;
			result.errorDetail = static_cast<DWORD>( folderResult );
			return result;
		}

		CString fallbackDirectory = CString( localAppData ) + L"\\" + appDataFolderName;
		if( not EnsureWritableDirectory( fallbackDirectory ) )
		{
			SetSystemError( result, AccountInfoError::noStorage );
			return result;
		}

		result.path = fallbackDirectory + L"\\" + dataFileName;
		result.success = true;
		return result;
	}

	template<typename T>
	std::vector<BYTE> AppendValue( std::vector<BYTE> data, T value )
	{
		auto const* bytes = reinterpret_cast<BYTE const*>( &value );
		data.insert( data.end(), bytes, bytes + sizeof( value ) );
		return data;
	}

	std::vector<BYTE> AppendString( std::vector<BYTE> data, CString const& value )
	{
		DWORD length = static_cast<DWORD>( value.GetLength() );
		data = AppendValue( std::move( data ), length );
		auto const* bytes = reinterpret_cast<BYTE const*>( static_cast<LPCWSTR>( value ) );
		data.insert( data.end(), bytes, bytes + length * sizeof( wchar_t ) );
		return data;
	}

	template<typename T>
	struct ValueReadResult
	{
		bool success{};
		T value{};
		BYTE const* next{};

		explicit operator bool() const noexcept { return this->success; }
	};

	struct StringReadResult
	{
		bool success{};
		CString value;
		BYTE const* next{};

		explicit operator bool() const noexcept { return this->success; }
	};

	struct AccountReadResult
	{
		bool success{};
		AccountInfo account;
		BYTE const* next{};

		explicit operator bool() const noexcept { return this->success; }
	};

	struct AccountListReadResult
	{
		bool success{};
		std::vector<AccountInfo> accounts;

		explicit operator bool() const noexcept { return this->success; }
	};

	template<typename T>
	ValueReadResult<T> ReadValue( BYTE const* current, BYTE const* end )
	{
		ValueReadResult<T> result;
		if( static_cast<std::size_t>( end - current ) < sizeof( result.value ) )
			return result;
		memcpy( &result.value, current, sizeof( result.value ) );
		result.next = current + sizeof( result.value );
		result.success = true;
		return result;
	}

	StringReadResult ReadString( BYTE const* current, BYTE const* end )
	{
		StringReadResult result;
		auto lengthResult = ReadValue<DWORD>( current, end );
		if( not lengthResult || lengthResult.value > 4096 )
			return result;
		current = lengthResult.next;
		std::size_t byteLength = static_cast<std::size_t>( lengthResult.value ) * sizeof( wchar_t );
		if( static_cast<std::size_t>( end - current ) < byteLength )
			return result;
		result.value.SetString( reinterpret_cast<wchar_t const*>( current ), static_cast<int>( lengthResult.value ) );
		result.next = current + byteLength;
		result.success = true;
		return result;
	}

	AccountReadResult ReadAccountInfo( BYTE const* current, BYTE const* end )
	{
		AccountReadResult result;
		auto name = ReadString( current, end );
		if( not name )
			return result;
		current = name.next;
		result.account.name = std::move( name.value );

		auto iban = ReadString( current, end );
		if( not iban )
			return result;
		current = iban.next;
		result.account.iban = std::move( iban.value );

		auto bic = ReadString( current, end );
		if( not bic )
			return result;
		current = bic.next;
		result.account.bic = std::move( bic.value );

		auto amount = ReadString( current, end );
		if( not amount )
			return result;
		current = amount.next;
		result.account.amount = std::move( amount.value );

		auto purpose = ReadString( current, end );
		if( not purpose )
			return result;
		result.account.purpose = std::move( purpose.value );
		result.next = purpose.next;
		result.success = true;
		return result;
	}

	AccountListReadResult ReadAccountInfoList( BYTE const* data, DWORD size )
	{
		AccountListReadResult result;
		std::vector<AccountInfo> accounts;
		BYTE const* end = data + size;
		auto magicResult = ReadValue<DWORD>( data, end );
		if( not magicResult )
			return result;
		BYTE const* current = magicResult.next;

		if( magicResult.value == previousFileMagic )
		{
			auto account = ReadAccountInfo( current, end );
			if( not account || account.next != end )
				return result;
			accounts.push_back( std::move( account.account ) );
			result.accounts = std::move( accounts );
			result.success = true;
			return result;
		}
		if( magicResult.value != fileMagic )
			return result;

		auto countResult = ReadValue<DWORD>( current, end );
		if( not countResult || countResult.value > AccountInfoStore::MaxRecentAccounts )
			return result;
		current = countResult.next;
		for( DWORD i = 0; i < countResult.value; ++i )
		{
			auto account = ReadAccountInfo( current, end );
			if( not account )
				return result;
			current = account.next;
			accounts.push_back( std::move( account.account ) );
		}
		result.success = current == end;
		if( result.success )
			result.accounts = std::move( accounts );
		return result;
	}
}

	AccountInfoLoadResult AccountInfoStore::Load()
{
	AccountInfoLoadResult result;
	auto storagePath = GetStoragePath();
	if( not storagePath )
	{
		result.error = storagePath.error;
		result.errorDetail = storagePath.errorDetail;
		return result;
	}
	CString const& path = storagePath.path;

	HANDLE file = CreateFileW( path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
							   FILE_ATTRIBUTE_NORMAL, nullptr );
	if( file == INVALID_HANDLE_VALUE )
	{
		DWORD code = GetLastError();
		if( code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND )
		{
			result.error = AccountInfoError::success;
			return result;
		}
		SetSystemError( result, AccountInfoError::openFile, code );
		return result;
	}

	LARGE_INTEGER fileSize{};
	if( not GetFileSizeEx( file, &fileSize ) || fileSize.QuadPart <= 0 || fileSize.QuadPart > maxFileSize )
	{
		CloseHandle( file );
		result.error = AccountInfoError::invalidFileSize;
		return result;
	}

	std::vector<BYTE> encrypted( static_cast<std::size_t>( fileSize.QuadPart ) );
	DWORD bytesRead = 0;
	BOOL readResult = ReadFile( file, encrypted.data(), static_cast<DWORD>( encrypted.size() ), &bytesRead, nullptr );
	DWORD readError = readResult ? ERROR_SUCCESS : GetLastError();
	CloseHandle( file );
	if( not readResult || bytesRead != encrypted.size() )
	{
		SetSystemError( result, AccountInfoError::readFile,
						readError == ERROR_SUCCESS ? ERROR_HANDLE_EOF : readError );
		return result;
	}

	DATA_BLOB input{ bytesRead, encrypted.data() };
	DATA_BLOB output{};
	if( not CryptUnprotectData( &input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output ) )
	{
		SetSystemError( result, AccountInfoError::decryptData );
		return result;
	}

	auto parsed = ReadAccountInfoList( output.pbData, output.cbData );
	SecureZeroMemory( output.pbData, output.cbData );
	LocalFree( output.pbData );
	if( not parsed )
		result.error = AccountInfoError::invalidDataFormat;
	else
		result.error = AccountInfoError::success;
	result.accounts = std::move( parsed.accounts );
	return result;
}

AccountInfoSaveResult AccountInfoStore::Save( std::vector<AccountInfo> const& accounts )
{
	AccountInfoSaveResult result;
	if( accounts.size() > MaxRecentAccounts )
	{
		result.error = AccountInfoError::tooManyAccounts;
		return result;
	}
	for( auto const& account : accounts )
	{
		if( account.name.GetLength() > 4096 || account.iban.GetLength() > 4096 ||
			account.bic.GetLength() > 4096 || account.amount.GetLength() > 4096 ||
			account.purpose.GetLength() > 4096 )
		{
			result.error = AccountInfoError::dataTooLong;
			return result;
		}
	}

	auto storagePath = GetStoragePath();
	if( not storagePath )
	{
		result.error = storagePath.error;
		result.errorDetail = storagePath.errorDetail;
		return result;
	}
	CString const& path = storagePath.path;

	std::vector<BYTE> plain;
	plain = AppendValue( std::move( plain ), fileMagic );
	plain = AppendValue( std::move( plain ), static_cast<DWORD>( accounts.size() ) );
	for( auto const& account : accounts )
	{
		plain = AppendString( std::move( plain ), account.name );
		plain = AppendString( std::move( plain ), account.iban );
		plain = AppendString( std::move( plain ), account.bic );
		plain = AppendString( std::move( plain ), account.amount );
		plain = AppendString( std::move( plain ), account.purpose );
	}

	DATA_BLOB input{ static_cast<DWORD>( plain.size() ), plain.data() };
	DATA_BLOB output{};
	if( not CryptProtectData( &input, L"EPC QR Kontodaten", nullptr, nullptr, nullptr,
							  CRYPTPROTECT_UI_FORBIDDEN, &output ) )
	{
		DWORD code = GetLastError();
		SecureZeroMemory( plain.data(), plain.size() );
		SetSystemError( result, AccountInfoError::encryptData, code );
		return result;
	}
	SecureZeroMemory( plain.data(), plain.size() );

	wchar_t temporary[MAX_PATH]{};
	CString directory = path.Left( path.ReverseFind( L'\\' ) );
	if( GetTempFileNameW( directory, L"epc", 0, temporary ) == 0 )
	{
		DWORD code = GetLastError();
		SecureZeroMemory( output.pbData, output.cbData );
		LocalFree( output.pbData );
		SetSystemError( result, AccountInfoError::createTemporaryFile, code );
		return result;
	}

	HANDLE file = CreateFileW( temporary, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
							  FILE_ATTRIBUTE_NORMAL, nullptr );
	if( file == INVALID_HANDLE_VALUE )
	{
		DWORD code = GetLastError();
		DeleteFileW( temporary );
		SecureZeroMemory( output.pbData, output.cbData );
		LocalFree( output.pbData );
		SetSystemError( result, AccountInfoError::openTemporaryFile, code );
		return result;
	}

	DWORD bytesWritten = 0;
	BOOL writeResult = WriteFile( file, output.pbData, output.cbData, &bytesWritten, nullptr );
	DWORD writeError = writeResult ? ERROR_SUCCESS : GetLastError();
	BOOL flushResult = writeResult ? FlushFileBuffers( file ) : FALSE;
	if( writeResult && not flushResult )
		writeError = GetLastError();
	CloseHandle( file );
	SecureZeroMemory( output.pbData, output.cbData );
	LocalFree( output.pbData );
	if( not writeResult || bytesWritten != output.cbData || not flushResult )
	{
		DeleteFileW( temporary );
		SetSystemError( result, AccountInfoError::writeFile,
						writeError == ERROR_SUCCESS ? ERROR_WRITE_FAULT : writeError );
		return result;
	}

	if( not MoveFileExW( temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) )
	{
		DWORD code = GetLastError();
		DeleteFileW( temporary );
		SetSystemError( result, AccountInfoError::updateFile, code );
		return result;
	}
	result.error = AccountInfoError::success;
	return result;
}
