#include "pch.h"
#include "GlobalAllocGuard.h"

#include <utility>

GlobalAllocGuard::GlobalAllocGuard(SIZE_T bytes, UINT flags) noexcept
	: memory(::GlobalAlloc(flags, bytes))
{}

GlobalAllocGuard::~GlobalAllocGuard()
{
	free();
}

GlobalAllocGuard::GlobalAllocGuard(GlobalAllocGuard&& other) noexcept
{
	swap( other );
}

GlobalAllocGuard& GlobalAllocGuard::operator=(GlobalAllocGuard&& other) noexcept
{
	if( this != &other)
	{
		GlobalAllocGuard{std::move(other)}.swap(*this);
	}
	return *this;
}

void GlobalAllocGuard::swap(GlobalAllocGuard & other) noexcept
{
	std::swap(this->memory,other.memory);
}


HGLOBAL GlobalAllocGuard::release() noexcept
{
	return std::exchange(this->memory,nullptr);
}

void	GlobalAllocGuard::free() noexcept
{
	if( auto handle = release() )
		::GlobalFree( handle );
}

GlobalLockGuard::GlobalLockGuard(HGLOBAL memory) noexcept
	: memory(memory)
	, lockedMemory(::GlobalLock(memory))
{}

GlobalLockGuard::~GlobalLockGuard()
{
	unlock();
}

GlobalLockGuard::GlobalLockGuard(GlobalLockGuard&& other) noexcept
{
	swap( other );
}

GlobalLockGuard& GlobalLockGuard::operator=(GlobalLockGuard&& other) noexcept
{
	if( this != &other )//so dämlich kann doch niemand sein, dass er sich selbst zuweist, oder?
		GlobalLockGuard{std::move(other)}.swap(*this);
	return *this;
}

void GlobalLockGuard::swap(GlobalLockGuard & other)
{
	std::swap(this->memory,other.memory);
	std::swap(this->lockedMemory,other.lockedMemory);
}

void GlobalLockGuard::unlock()
{
	if( std::exchange(this->lockedMemory, nullptr) )
	{
		::GlobalUnlock(this->memory);
	}
}
