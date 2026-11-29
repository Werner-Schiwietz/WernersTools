#include "pch.h"
#include "DataBlobGuard.h"

#include <utility>

DataBlobGuard::DataBlobGuard( DATA_BLOB& value ) noexcept
	: blob( std::exchange( value, DATA_BLOB{} ) )
{}

DataBlobGuard::~DataBlobGuard()
{
	this->free();
}

DataBlobGuard::DataBlobGuard( DataBlobGuard const& other ) noexcept
	: blob( other.blob )
	, owner( false )
{}

DataBlobGuard& DataBlobGuard::operator=( DataBlobGuard const& other ) noexcept
{
	if( this != &other )
	{
		if( this->owner && this->blob.pbData == other.blob.pbData )
			return *this;
		this->free();
		this->blob = other.blob;
		this->owner = false;
	}
	return *this;
}

DataBlobGuard::DataBlobGuard( DataBlobGuard&& other ) noexcept
	: blob( std::exchange( other.blob, DATA_BLOB{} ) )
	, owner( std::exchange( other.owner, false ) )
{}

DataBlobGuard& DataBlobGuard::operator=( DataBlobGuard&& other ) noexcept
{
	this->attach( std::move( other ) );
	return *this;
}

void DataBlobGuard::attach( DataBlobGuard&& value ) noexcept
{
	if( this == &value )
		return;

	if( this->blob.pbData == value.blob.pbData )
	{
		this->owner = this->owner || value.owner;
		this->blob = value.detach();
	}
	else
	{
		this->free();
		this->owner = std::exchange( value.owner, false );
		this->blob = value.blob;
	}
}

void DataBlobGuard::adopt() noexcept
{
	this->owner = true;
}

DATA_BLOB DataBlobGuard::detach() noexcept
{
	this->owner = false;
	return this->blob;
}

void DataBlobGuard::free() noexcept
{
	if( this->owner && this->blob.pbData != nullptr )
	{
		SecureZeroMemory( this->blob.pbData, this->blob.cbData );
		::LocalFree( this->blob.pbData );
	}
	this->blob = {};
}
