#include "pch.h"
#include "BicDatabase.h"
#include "resource.h"

UINT GetResourceId( BicDatabaseError value )
{
	switch( value )
	{
		case BicDatabaseError::executablePath: return IDS_BIC_ERROR_EXECUTABLE_PATH;
		case BicDatabaseError::executablePathTooLong: return IDS_BIC_ERROR_PATH_TOO_LONG;
		case BicDatabaseError::executableDirectory: return IDS_BIC_ERROR_EXECUTABLE_DIR;
		case BicDatabaseError::localAppData: return IDS_BIC_ERROR_LOCAL_APP_DATA;
		case BicDatabaseError::noDatabaseStorage: return IDS_BIC_ERROR_NO_STORAGE;
		case BicDatabaseError::invalidBundesbankCsv: return IDS_BIC_ERROR_INVALID_CSV;
		case BicDatabaseError::incompleteBundesbankData: return IDS_BIC_ERROR_INCOMPLETE_DATA;
		case BicDatabaseError::httpsSession: return IDS_BIC_ERROR_HTTPS_SESSION;
		case BicDatabaseError::bundesbankConnection: return IDS_BIC_ERROR_CONNECTION;
		case BicDatabaseError::httpsRequest: return IDS_BIC_ERROR_HTTPS_REQUEST;
		case BicDatabaseError::bundesbankRequest: return IDS_BIC_ERROR_REQUEST;
		case BicDatabaseError::queryHttpStatus: return IDS_BIC_ERROR_QUERY_STATUS;
		case BicDatabaseError::httpStatus: return IDS_BIC_ERROR_HTTP_STATUS;
		case BicDatabaseError::readResponse: return IDS_BIC_ERROR_READ_RESPONSE;
		case BicDatabaseError::responseTooLarge: return IDS_BIC_ERROR_RESPONSE_TOO_LARGE;
		case BicDatabaseError::incompleteResponse: return IDS_BIC_ERROR_INCOMPLETE_RESPONSE;
		case BicDatabaseError::csvNotFound: return IDS_BIC_ERROR_CSV_NOT_FOUND;
		case BicDatabaseError::invalidCsvLink: return IDS_BIC_ERROR_INVALID_CSV_LINK;
		case BicDatabaseError::invalidCsvPath: return IDS_BIC_ERROR_INVALID_CSV_PATH;
		case BicDatabaseError::invalidCsvPathEncoding: return IDS_BIC_ERROR_CSV_PATH_ENCODING;
		case BicDatabaseError::createTemporaryFile: return IDS_BIC_ERROR_CREATE_TEMP_FILE;
		case BicDatabaseError::openTemporaryFile: return IDS_BIC_ERROR_OPEN_TEMP_FILE;
		case BicDatabaseError::writeDatabase: return IDS_BIC_ERROR_WRITE_DATABASE;
		case BicDatabaseError::updateDatabase: return IDS_BIC_ERROR_UPDATE_DATABASE;
		case BicDatabaseError::openDatabase: return IDS_BIC_ERROR_OPEN_DATABASE;
		case BicDatabaseError::invalidDatabaseSize: return IDS_BIC_ERROR_DATABASE_SIZE;
		case BicDatabaseError::readDatabase: return IDS_BIC_ERROR_READ_DATABASE;
		case BicDatabaseError::invalidDatabaseRecord: return IDS_BIC_ERROR_INVALID_RECORD;
		case BicDatabaseError::incompleteDatabase: return IDS_BIC_ERROR_INCOMPLETE_DATABASE;
		case BicDatabaseError::success: return IDS_ERROR_SUCCESS;
		case BicDatabaseError::unknown:
		default: return IDS_BIC_ERROR_UNKNOWN;
	}
}

#include <winhttp.h>
#include <shlobj.h>
#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <unordered_map>
#include <vector>

#pragma comment( lib, "Winhttp.lib" )
#pragma comment( lib, "Shell32.lib" )

namespace
{
	template<typename Character, typename Traits, typename Allocator>
	Character const* StringData( std::basic_string<Character, Traits, Allocator> const& value ) noexcept
	{
		return value.c_str();
	}

	template<typename Character, class StringTraits>
	auto StringData( ATL::CStringT<Character, StringTraits> const& value ) noexcept
	{
		return value.GetString();
	}

	constexpr wchar_t dataFolderName[] = L"Data";
	constexpr wchar_t localFolderName[] = L"EPC_QR";
	constexpr wchar_t databaseFileName[] = L"blz-bic-de.csv";
	constexpr wchar_t bundesbankHost[] = L"www.bundesbank.de";
	constexpr wchar_t bundesbankPage[] = L"/de/aufgaben/unbarer-zahlungsverkehr/serviceangebot/bankleitzahlen/download-bankleitzahlen-602592";
	constexpr std::string_view csvFileName = "blz-aktuell-csv-data.csv";
	constexpr std::size_t maxDownloadSize = 20 * 1024 * 1024;

	template<typename T>
	struct OperationResult
	{
		T value{};
		BicDatabaseError error{BicDatabaseError::unknown};
		DWORD errorDetail{};

		explicit operator bool() const noexcept { return Success(this->error); }

		template<typename U = T>
		auto c_str() const noexcept -> decltype( StringData( std::declval<U const&>() ) )
			requires std::is_same_v<U, T>
		{
			return StringData( this->value );
		}
	};

	struct StatusResult
	{
		BicDatabaseError error{BicDatabaseError::unknown};
		DWORD errorDetail{};

		explicit operator bool() const noexcept { return Success(this->error); }
	};

	struct BankRecord
	{
		std::string bic;
		std::string bankName;
	};

	std::unordered_map<std::string, BankRecord> bankByBlz;

	template<typename Result, typename Error>
	Result MakeSystemError( Error error, DWORD code = GetLastError() )
	{
		static_assert( std::is_enum_v<Error> );
		Result result;
		result.error = error;
		result.errorDetail = code;
		return result;
	}

	bool EnsureWritableDirectory( CString const& directory )
	{
		if( not CreateDirectoryW( directory, nullptr ) && GetLastError() != ERROR_ALREADY_EXISTS )
			return false;

		wchar_t temporary[MAX_PATH]{};
		if( GetTempFileNameW( directory, L"bic", 0, temporary ) == 0 )
			return false;
		return DeleteFileW( temporary ) != FALSE;
	}

	OperationResult<CString> GetDatabasePath()
	{
		std::vector<wchar_t> executablePath( MAX_PATH );
		for( ;; )
		{
			DWORD length = GetModuleFileNameW( nullptr, executablePath.data(),
												static_cast<DWORD>( executablePath.size() ) );
			if( length == 0 )
			{
				return MakeSystemError<OperationResult<CString>>( BicDatabaseError::executablePath );
			}
			if( length < executablePath.size() - 1 )
				break;
			if( executablePath.size() >= 32768 )
			{
				OperationResult<CString> result;
				result.error = BicDatabaseError::executablePathTooLong;
				return result;
			}
			executablePath.resize( std::min<std::size_t>( executablePath.size() * 2, 32768 ) );
		}

		CString executableDirectory( executablePath.data(), static_cast<int>( wcslen( executablePath.data() ) ) );
		int separator = executableDirectory.ReverseFind( L'\\' );
		if( separator < 0 )
		{
			OperationResult<CString> result;
			result.error = BicDatabaseError::executableDirectory;
			return result;
		}

		CString portableDirectory = executableDirectory.Left( separator ) + L"\\" + dataFolderName;
		if( EnsureWritableDirectory( portableDirectory ) )
		{
			return {.value=portableDirectory + L"\\" + databaseFileName, .error=BicDatabaseError::success};
		}

		wchar_t localAppData[MAX_PATH]{};
		HRESULT folderResult = SHGetFolderPathW( nullptr, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE,
											 nullptr, SHGFP_TYPE_CURRENT, localAppData );
		if( FAILED( folderResult ) )
		{
			OperationResult<CString> result;
			result.error = BicDatabaseError::localAppData;
			result.errorDetail = static_cast<DWORD>( folderResult );
			return result;
		}

		CString fallbackDirectory = CString( localAppData ) + L"\\" + localFolderName;
		if( not EnsureWritableDirectory( fallbackDirectory ) )
		{
			return MakeSystemError<OperationResult<CString>>( BicDatabaseError::noDatabaseStorage );
		}
		return {.value=fallbackDirectory + L"\\" + databaseFileName, .error=BicDatabaseError::success};
	}

	bool IsAsciiDigit( char value )
	{
		return value >= '0' && value <= '9';
	}

	bool IsBic( std::string_view bic )
	{
		if( bic.size() != 8 && bic.size() != 11 )
			return false;
		for( char value : bic )
		{
			if( not ( ( value >= 'A' && value <= 'Z' ) || IsAsciiDigit( value ) ) )
				return false;
		}
		return bic.substr( 4, 2 ) == "DE";
	}

	std::vector<std::string_view> SplitCsvRow( std::string_view row )
	{
		std::vector<std::string_view> fields;
		std::size_t position = 0;
		while( position <= row.size() )
		{
			if( position < row.size() && row[position] == '"' )
			{
				std::size_t start = ++position;
				while( position < row.size() )
				{
					if( row[position] == '"' )
					{
						if( position + 1 < row.size() && row[position + 1] == '"' )
						{
							position += 2;
							continue;
						}
						break;
					}
					++position;
				}
				fields.push_back( row.substr( start, position - start ) );
				if( position < row.size() )
					++position;
				if( position < row.size() && row[position] == ';' )
					++position;
				else if( position < row.size() )
					return {};
			}
			else
			{
				std::size_t end = row.find( ';', position );
				if( end == std::string_view::npos )
				{
					fields.push_back( row.substr( position ) );
					break;
				}
				fields.push_back( row.substr( position, end - position ) );
				position = end + 1;
			}
			if( position == row.size() )
			{
				fields.emplace_back();
				break;
			}
		}
		return fields;
	}

	OperationResult<std::unordered_map<std::string, BankRecord>> ParseBundesbankCsv( std::string const& csv )
	{
		OperationResult<std::unordered_map<std::string, BankRecord>> result;
		std::unordered_map<std::string, BankRecord> records;
		std::size_t position = 0;
		bool headerFound = false;
		while( position < csv.size() )
		{
			std::size_t end = csv.find( '\n', position );
			if( end == std::string::npos )
				end = csv.size();
			std::string_view row( csv.data() + position, end - position );
			if( not row.empty() && row.back() == '\r' )
				row.remove_suffix( 1 );
			if( not headerFound && row.size() >= 3 &&
				static_cast<unsigned char>( row[0] ) == 0xEF &&
				static_cast<unsigned char>( row[1] ) == 0xBB &&
				static_cast<unsigned char>( row[2] ) == 0xBF )
				row.remove_prefix( 3 );
			position = end + ( end < csv.size() ? 1 : 0 );
			if( row.empty() )
				continue;

			auto fields = SplitCsvRow( row );
			if( not headerFound )
			{
				if( fields.size() < 13 || fields[0] != "Bankleitzahl" ||
					fields[1] != "Merkmal" || fields[2] != "Bezeichnung" || fields[7] != "BIC" )
				{
					result.error = BicDatabaseError::invalidBundesbankCsv;
					return result;
				}
				headerFound = true;
				continue;
			}

			if( fields.size() < 13 || fields[1] != "1" || fields[10] == "D" )
				continue;
			std::string_view blz = fields[0];
			std::string_view bankName = fields[2];
			std::string_view bic = fields[7];
			if( blz.size() != 8 || not std::all_of( blz.begin(), blz.end(), IsAsciiDigit ) ||
				not IsBic( bic ) || bankName.empty() )
				continue;
			records[std::string( blz )] = {std::string( bic ), std::string( bankName )};
		}

		if( not headerFound || records.size() < 100 )
		{
			result.error = BicDatabaseError::incompleteBundesbankData;
			return result;
		}
		return {.value=std::move( records ), .error=BicDatabaseError::success};
	}

	OperationResult<std::string> HttpGet( std::wstring const& path )
	{
		OperationResult<std::string> result;
		HINTERNET session = WinHttpOpen( L"EPC QR BIC updater/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
										 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0 );
		if( session == nullptr )
		{
			return MakeSystemError<decltype(result)>( BicDatabaseError::httpsSession );
		}
		WinHttpSetTimeouts( session, 10000, 10000, 15000, 15000 );

		HINTERNET connection = WinHttpConnect( session, bundesbankHost, INTERNET_DEFAULT_HTTPS_PORT, 0 );
		if( connection == nullptr )
		{
			auto errorResult = MakeSystemError<decltype(result)>( BicDatabaseError::bundesbankConnection );
			WinHttpCloseHandle( session );
			return errorResult;
		}

		HINTERNET request = WinHttpOpenRequest( connection, L"GET", path.c_str(), nullptr,
													WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
													WINHTTP_FLAG_SECURE );
		if( request == nullptr )
		{
			auto errorResult = MakeSystemError<decltype(result)>( BicDatabaseError::httpsRequest );
			WinHttpCloseHandle( connection );
			WinHttpCloseHandle( session );
			return errorResult;
		}

		if( not WinHttpSendRequest( request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
								   WINHTTP_NO_REQUEST_DATA, 0, 0, 0 ) ||
			not WinHttpReceiveResponse( request, nullptr ) )
		{
			result = MakeSystemError<decltype(result)>( BicDatabaseError::bundesbankRequest );
		}
		else
		{
			DWORD status = 0;
			DWORD statusSize = sizeof( status );
			if( not WinHttpQueryHeaders( request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
											 WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
											 WINHTTP_NO_HEADER_INDEX ) )
			{
				result = MakeSystemError<decltype(result)>( BicDatabaseError::queryHttpStatus );
			}
			else if( status != HTTP_STATUS_OK )
			{
				result.error = BicDatabaseError::httpStatus;
				result.errorDetail = status;
			}
			else
			{
				for( ;; )
				{
					DWORD available = 0;
					if( not WinHttpQueryDataAvailable( request, &available ) )
					{
						result = MakeSystemError<decltype(result)>( BicDatabaseError::readResponse );
						break;
					}
					if( available == 0 )
					{
						result.error = BicDatabaseError::success;
						break;
					}
					if( result.value.size() + available > maxDownloadSize )
					{
						result.error = BicDatabaseError::responseTooLarge;
						break;
					}
					std::size_t offset = result.value.size();
					result.value.resize( offset + available );
					DWORD bytesRead = 0;
					if( not WinHttpReadData( request, result.value.data() + offset, available, &bytesRead ) ||
						bytesRead != available )
					{
						result = MakeSystemError<decltype(result)>( BicDatabaseError::incompleteResponse );
						break;
					}
				}
			}
		}

		WinHttpCloseHandle( request );
		WinHttpCloseHandle( connection );
		WinHttpCloseHandle( session );
		if( not result )
			result.value.clear();
		return result;
	}

	OperationResult<std::wstring> FindCurrentCsvPath( std::string const& html )
	{
		OperationResult<std::wstring> result;
		std::size_t filePosition = html.find( csvFileName );
		if( filePosition == std::string::npos )
		{
			result.error = BicDatabaseError::csvNotFound;
			return result;
		}
		std::size_t quoteStart = html.find_last_of( "\"'", filePosition );
		std::size_t hrefStart = quoteStart == std::string::npos ? std::string::npos : html.rfind( "href", quoteStart );
		std::size_t quoteEnd = html.find_first_of( "\"'", filePosition );
		if( hrefStart == std::string::npos || quoteEnd == std::string::npos || quoteEnd <= quoteStart )
		{
			result.error = BicDatabaseError::invalidCsvLink;
			return result;
		}

		std::string url = html.substr( quoteStart + 1, quoteEnd - quoteStart - 1 );
		constexpr std::string_view origin = "https://www.bundesbank.de";
		if( url.compare( 0, origin.size(), origin ) == 0 )
			url.erase( 0, origin.size() );
		if( url.empty() || url.front() != '/' || url.find( ".." ) != std::string::npos ||
			url.find( csvFileName ) == std::string::npos )
		{
			result.error = BicDatabaseError::invalidCsvPath;
			return result;
		}

		int required = MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, url.data(),
												 static_cast<int>( url.size() ), nullptr, 0 );
		if( required <= 0 )
		{
			result.error = BicDatabaseError::invalidCsvPathEncoding;
			return result;
		}
		result.value.resize( required );
		MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, url.data(), static_cast<int>( url.size() ),
							 result.value.data(), required );
		return {.value=std::move( result.value ), .error=BicDatabaseError::success};
	}

	std::string EscapeCsvField( std::string_view value )
	{
		if( value.find_first_of( ";\"\r\n" ) == std::string_view::npos )
			return std::string( value );
		std::string escaped = "\"";
		for( char character : value )
		{
			if( character == '\"' )
				escaped += "\"\"";
			else
				escaped += character;
		}
		escaped += '\"';
		return escaped;
	}

	StatusResult WriteDatabaseFile( CString const& path,
									std::unordered_map<std::string, BankRecord> const& records )
	{
		StatusResult result;
		CString directory = path.Left( path.ReverseFind( L'\\' ) );
		wchar_t temporary[MAX_PATH]{};
		if( GetTempFileNameW( directory, L"bic", 0, temporary ) == 0 )
		{
			return MakeSystemError<StatusResult>( BicDatabaseError::createTemporaryFile );
		}

		HANDLE file = CreateFileW( temporary, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
								  FILE_ATTRIBUTE_NORMAL, nullptr );
		if( file == INVALID_HANDLE_VALUE )
		{
			DWORD code = GetLastError();
			DeleteFileW( temporary );
			return MakeSystemError<StatusResult>( BicDatabaseError::openTemporaryFile, code );
		}

		std::string content = "# Deutsche Bundesbank BLZ/BIC/Bankname, ohne Gewaehr\r\nBLZ;BIC;Bankname\r\n";
		for( auto const& [blz, record] : records )
			content += blz + ";" + record.bic + ";" + EscapeCsvField( record.bankName ) + "\r\n";

		DWORD bytesWritten = 0;
		BOOL writeResult = WriteFile( file, content.data(), static_cast<DWORD>( content.size() ),
									  &bytesWritten, nullptr );
		DWORD writeError = writeResult ? ERROR_SUCCESS : GetLastError();
		BOOL flushResult = writeResult ? FlushFileBuffers( file ) : FALSE;
		if( writeResult && not flushResult )
			writeError = GetLastError();
		CloseHandle( file );
		if( not writeResult || bytesWritten != content.size() || not flushResult )
		{
			DeleteFileW( temporary );
			return MakeSystemError<StatusResult>( BicDatabaseError::writeDatabase,
												writeError == ERROR_SUCCESS ? ERROR_WRITE_FAULT : writeError );
		}
		if( not MoveFileExW( temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) )
		{
			DWORD code = GetLastError();
			DeleteFileW( temporary );
			return MakeSystemError<StatusResult>( BicDatabaseError::updateDatabase, code );
		}
		return {.error=BicDatabaseError::success};
	}

	OperationResult<std::unordered_map<std::string, BankRecord>> LoadLocalDatabase( CString const& path )
	{
		OperationResult<std::unordered_map<std::string, BankRecord>> result;
		HANDLE file = CreateFileW( path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
								   FILE_ATTRIBUTE_NORMAL, nullptr );
		if( file == INVALID_HANDLE_VALUE )
		{
			DWORD code = GetLastError();
			if( code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND )
			{
				result.error = BicDatabaseError::success;
				return result;
			}
			return MakeSystemError<decltype(result)>( BicDatabaseError::openDatabase, code );
		}

		LARGE_INTEGER size{};
		if( not GetFileSizeEx( file, &size ) || size.QuadPart <= 0 || size.QuadPart > maxDownloadSize )
		{
			CloseHandle( file );
			result.error = BicDatabaseError::invalidDatabaseSize;
			return result;
		}

		std::string content( static_cast<std::size_t>( size.QuadPart ), '\0' );
		DWORD bytesRead = 0;
		BOOL readResult = ReadFile( file, content.data(), static_cast<DWORD>( content.size() ), &bytesRead, nullptr );
		DWORD readError = readResult ? ERROR_SUCCESS : GetLastError();
		CloseHandle( file );
		if( not readResult || bytesRead != content.size() )
		{
			return MakeSystemError<decltype(result)>( BicDatabaseError::readDatabase,
												readError == ERROR_SUCCESS ? ERROR_HANDLE_EOF : readError );
		}

		std::unordered_map<std::string, BankRecord> records;
		std::size_t position = 0;
		while( position < content.size() )
		{
			std::size_t end = content.find( '\n', position );
			if( end == std::string::npos )
				end = content.size();
			std::string_view line( content.data() + position, end - position );
			if( not line.empty() && line.back() == '\r' )
				line.remove_suffix( 1 );
			position = end + ( end < content.size() ? 1 : 0 );
			if( line.empty() || line.front() == '#' )
				continue;
			auto fields = SplitCsvRow( line );
			if( fields.size() == 2 && fields[0] == "BLZ" && fields[1] == "BIC" )
				continue;
			if( fields.size() == 3 && fields[0] == "BLZ" && fields[1] == "BIC" && fields[2] == "Bankname" )
				continue;
			if( ( fields.size() != 2 && fields.size() != 3 ) || fields[0].size() != 8 ||
				not std::all_of( fields[0].begin(), fields[0].end(), IsAsciiDigit ) || not IsBic( fields[1] ) )
			{
				result.error = BicDatabaseError::invalidDatabaseRecord;
				return result;
			}
			records[std::string( fields[0] )] = {std::string( fields[1] ),
				fields.size() == 3 ? std::string( fields[2] ) : std::string{}};
		}
		if( records.size() < 100 )
		{
			result.error = BicDatabaseError::incompleteDatabase;
			return result;
		}
		return {.value=std::move( records ), .error=BicDatabaseError::success};
	}
}

BicDatabaseLoadResult BicDatabase::Load()
{
	auto databasePath = GetDatabasePath();
	if( not databasePath )
	{
		BicDatabaseLoadResult result;
		result.error = databasePath.error;
		result.errorDetail = databasePath.errorDetail;
		return result;
	}
	auto loaded = LoadLocalDatabase( databasePath.value );
	if( not loaded )
	{
		BicDatabaseLoadResult result;
		result.error = loaded.error;
		result.errorDetail = loaded.errorDetail;
		return result;
	}

	if( loaded.value.empty() )
	{
		std::filesystem::path databaseFilePath( databasePath.c_str() );
		CString legacyPath = ( databaseFilePath.parent_path() / L"blz-bic.csv" ).c_str();
		
		if( auto legacyResult = LoadLocalDatabase( legacyPath ); not legacyResult )
		{
			BicDatabaseLoadResult result;
			result.error = legacyResult.error;
			result.errorDetail = legacyResult.errorDetail;
			return result;
		}
		else if( not legacyResult.value.empty() )
		{
			if( auto writeResult = WriteDatabaseFile( databasePath.value, legacyResult.value ); not writeResult )
			{
				BicDatabaseLoadResult result;
				result.error = writeResult.error;
				result.errorDetail = writeResult.errorDetail;
				return result;
			}
			loaded.value = std::move( legacyResult.value );
		}
	}

	bankByBlz = std::move( loaded.value );
	return {};
}

BicLookupResult BicDatabase::FindGermanIbanBic( CString const& iban )
{
	BicLookupResult result;
	CString& bic = result.bic;
	CString normalized = iban;
	normalized.Remove( L' ' );
	normalized.Trim();
	normalized.MakeUpper();
	if( normalized.GetLength() < 12 || normalized.Left( 2 ) != L"DE" )
		return result;

	std::string blz;
	blz.reserve( 8 );
	for( int index = 4; index < 12; ++index )
	{
		wchar_t digit = normalized[index];
		if( digit < L'0' || digit > L'9' )
			return result;
		blz.push_back( static_cast<char>( digit ) );
	}

	auto found = bankByBlz.find( blz );
	if( found == bankByBlz.end() )
		return result;
	for( char character : found->second.bic )
		bic += static_cast<wchar_t>( character );
	if( not found->second.bankName.empty() )
	{
		int length = MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, found->second.bankName.data(),
										  static_cast<int>( found->second.bankName.size() ), nullptr, 0 );
		if( length > 0 )
		{
			std::wstring bankName( length, L'\0' );
			if( MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, found->second.bankName.data(),
										 static_cast<int>( found->second.bankName.size() ), bankName.data(), length ) == length )
				result.bankName.SetString( bankName.data(), length );
		}
	}
	result.success = true;
	return result;
}

BicDatabaseUpdateResult BicDatabase::UpdateFromInternet()
{
	BicDatabaseUpdateResult result;
	result.error = BicDatabaseError::unknown;
	auto pageResult = HttpGet( bundesbankPage );
	if( not pageResult )
	{
		result.error = pageResult.error;
		result.errorDetail = pageResult.errorDetail;
		return result;
	}

	auto csvPathResult = FindCurrentCsvPath( pageResult.value );
	if( not csvPathResult )
	{
		result.error = csvPathResult.error;
		result.errorDetail = csvPathResult.errorDetail;
		return result;
	}

	auto csvResult = HttpGet( csvPathResult.value );
	if( not csvResult )
	{
		result.error = csvResult.error;
		result.errorDetail = csvResult.errorDetail;
		return result;
	}

	auto parseResult = ParseBundesbankCsv( csvResult.value );
	if( not parseResult )
	{
		result.error = parseResult.error;
		result.errorDetail = parseResult.errorDetail;
		return result;
	}
	auto downloaded = std::move( parseResult.value );

	auto databasePath = GetDatabasePath();
	if( not databasePath )
	{
		result.error = databasePath.error;
		result.errorDetail = databasePath.errorDetail;
		return result;
	}
	auto writeResult = WriteDatabaseFile( databasePath.value, downloaded );
	if( not writeResult )
	{
		result.error = writeResult.error;
		result.errorDetail = writeResult.errorDetail;
		return result;
	}

	bankByBlz = std::move( downloaded );
	result.updatedCount = bankByBlz.size();
	result.error = BicDatabaseError::success;
	return result;
}
