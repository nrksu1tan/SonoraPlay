#pragma once
#include <LayerCake.h>

class SuspendInhibitor final
{
public:
	SuspendInhibitor(const char* strApplication, const char* strReason) noexcept;
	~SuspendInhibitor();

private:
	void Inhibit(bool enable, const char* strApplication = nullptr, const char* strReason = nullptr) const noexcept;
};