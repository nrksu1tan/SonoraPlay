#include "SuspendInhibitor.h"
#include <spdlog/spdlog.h>
#include <assert.h>

using namespace std;
using namespace string_literals;

void SuspendInhibitor::Inhibit(bool enable, const char* strApplication /*= nullptr*/, const char* strReason /*= nullptr*/) const noexcept
{
	// Prevent OS from suspending
	(void)strApplication;
	(void)strReason;

	const EXECUTION_STATE prev = SetThreadExecutionState(ES_CONTINUOUS | (enable ? (ES_SYSTEM_REQUIRED | ES_AWAYMODE_REQUIRED) : 0));

	if (prev == 0)
	{
		spdlog::error("{} suspend mode failed", enable ? "Inhibit"s : "Uninhibit"s);
	}
	else
	{
		spdlog::debug("{} suspend mode successful", enable ? "Inhibit"s : "Uninhibit"s);
	}
}

SuspendInhibitor::SuspendInhibitor(const char* strApplication, const char* strReason) noexcept
{
	assert(strApplication);
	assert(strReason);

	Inhibit(true, strApplication, strReason);
}

SuspendInhibitor::~SuspendInhibitor()
{
	Inhibit(false);
}
