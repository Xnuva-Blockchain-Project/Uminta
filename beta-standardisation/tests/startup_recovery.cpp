// SPDX-License-Identifier: MIT
#include <node/startup_recovery.h>
#include <cassert>

int main()
{
    using node::DecideReindexRetry;
    using D = node::ReindexRetryDecision;
    bool stop{false};
    int prompts{0};
    const auto shutdown = [&] { return stop; };

    assert(DecideReindexRetry(shutdown, [&] { ++prompts; return true; }) == D::RETRY);
    assert(prompts == 1);
    assert(DecideReindexRetry(shutdown, [&] { ++prompts; return false; }) == D::DECLINED);
    assert(prompts == 2);

    stop = true;
    assert(DecideReindexRetry(shutdown, [&] { ++prompts; return true; }) == D::INTERRUPTED);
    assert(prompts == 2);
    assert(stop);

    stop = false;
    assert(DecideReindexRetry(shutdown, [&] { ++prompts; stop = true; return true; }) == D::INTERRUPTED);
    assert(prompts == 3);
    assert(stop);

    stop = false;
    assert(DecideReindexRetry(shutdown, [&] { ++prompts; stop = true; return false; }) == D::INTERRUPTED);
    assert(prompts == 4);
    assert(stop);
}
