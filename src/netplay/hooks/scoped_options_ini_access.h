#pragma once

#include "netplay/bridge/session_bridge.h"

namespace netplay::options
{
class ScopedOptionsIniAccess
{
public:
    explicit ScopedOptionsIniAccess(bool writeAccess)
    {
        acquired_ = netplay::bridge::BeginOptionsIniAccess(writeAccess, &overrideState_);
    }

    ~ScopedOptionsIniAccess()
    {
        Release();
    }

    ScopedOptionsIniAccess(const ScopedOptionsIniAccess&) = delete;
    ScopedOptionsIniAccess& operator=(
        const ScopedOptionsIniAccess&) = delete;

    bool Acquired() const
    {
        return acquired_;
    }

    const netplay::bridge::HostProtocolOverrideState& OverrideState() const
    {
        return overrideState_;
    }

    void Release()
    {
        if (acquired_)
        {
            netplay::bridge::EndOptionsIniAccess();
            acquired_ = false;
        }
    }

private:
    bool acquired_ = false;
    netplay::bridge::HostProtocolOverrideState overrideState_ = {};
};
}
