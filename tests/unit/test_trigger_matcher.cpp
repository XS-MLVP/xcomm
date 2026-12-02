#define CATCH_CONFIG_MAIN
#include "catch.hpp"

#include "trigger/matcher.h"
#include "xspcomm/xexpr.h"

using namespace xspcomm;
using detail::PatternMatcher;
using detail::PatternView;

TEST_CASE("Trigger matchers retain expression event modes across unknown samples", "[matcher]") {
    ExprEngine expr;
    XData value(1, XData::InOut);
    PatternView program;
    program.root = expr.NewSignal(&value);
    PatternMatcher enter(program);
    program.mode = XConditionMode::EachSample;
    PatternMatcher each(program);
    program.mode = XConditionMode::Change;
    PatternMatcher change(program);

    const unsigned samples[] = {0, 1, 1, 0, 1};
    const unsigned enters[] = {0, 1, 0, 0, 1};
    const unsigned changes[] = {0, 1, 0, 1, 1};
    for (size_t i = 0; i < 5; ++i) {
        value = samples[i];
        REQUIRE(enter.Advance(expr).completed == enters[i]);
        REQUIRE(each.Advance(expr).completed == samples[i]);
        REQUIRE(change.Advance(expr).completed == changes[i]);
    }
    value = "x";
    REQUIRE(enter.Advance(expr).completed == 0);
    REQUIRE(each.Advance(expr).completed == 0);
    REQUIRE(change.Advance(expr).completed == 0);
    value = 1;
    REQUIRE(enter.Advance(expr).completed == 0);
    REQUIRE(each.Advance(expr).completed == 1);
    REQUIRE(change.Advance(expr).completed == 0);
    enter.Clear();
    REQUIRE(enter.Advance(expr).completed == 1);
}

TEST_CASE("Trigger executions share a program without sharing history", "[matcher]") {
    ExprEngine expr;
    XData start(1, XData::InOut), done(1, XData::InOut);
    const std::vector<XSequenceStep> steps = {
        {XSequenceStepKind::Wait, expr.NewSignal(&start)},
        {XSequenceStepKind::Within, expr.NewSignal(&done), 1, 3}};
    PatternMatcher first({&steps}), second({&steps});
    start = 1;
    done = 0;
    REQUIRE(first.Advance(expr).started == 1);
    REQUIRE(first.States().size() == 1);
    REQUIRE(second.States().empty());
    start = 0;
    done = 1;
    REQUIRE(first.Advance(expr).completed == 1);
    REQUIRE(second.Advance(expr).completed == 0);
    REQUIRE(first.States().empty());
}

TEST_CASE("Trigger overlap reports capacity exhaustion and retains pending executions", "[matcher]") {
    ExprEngine expr;
    XData start(1, XData::InOut), done(1, XData::InOut);
    const std::vector<XSequenceStep> steps = {
        {XSequenceStepKind::Wait, expr.NewSignal(&start)},
        {XSequenceStepKind::Within, expr.NewSignal(&done), 1, 5}};
    PatternMatcher matcher({&steps});
    start = 1;
    done = 0;
    REQUIRE(matcher.Advance(expr, true, 2).peak_active == 1);
    REQUIRE(matcher.Advance(expr, true, 2).peak_active == 2);
    const auto exhausted = matcher.Advance(expr, true, 2);
    REQUIRE(exhausted.capacity_exhausted);
    REQUIRE(exhausted.started == 0);
    REQUIRE(matcher.States().size() == 2);
    matcher.Clear();
    REQUIRE(matcher.States().empty());
    start = 0;
    done = 1;
    REQUIRE(matcher.Advance(expr, true, 2).completed == 0);
}

TEST_CASE("Trigger FSM execution preserves completion counts for every terminal", "[matcher]") {
    ExprEngine expr;
    XData request(1, XData::InOut), response(1, XData::InOut);
    const auto req = expr.NewSignal(&request), rsp = expr.NewSignal(&response);
    const std::vector<XFsmTransition> transitions = {
        {0, req, 1, 0, false}, {1, rsp, 0, 7, true},
        {1, -1, 2, 0, false}, {2, rsp, 0, 8, true}};
    PatternMatcher matcher({nullptr, &transitions, 0});
    request = 1;
    response = 0;
    for (unsigned i = 0; i < 3; ++i) {
        REQUIRE(matcher.Advance(expr, true, 3).completed == 0);
        REQUIRE(matcher.States().size() == i + 1);
    }
    request = 0;
    response = 1;
    REQUIRE(matcher.Advance(expr, true, 3).completed == 3);
    REQUIRE(matcher.Count({7}) == 1);
    REQUIRE(matcher.Count({8}) == 2);
    REQUIRE(matcher.Count({7, 8}) == 3);
    REQUIRE(matcher.Count() == 3);
    REQUIRE(matcher.States().empty());
    matcher.Clear();
    REQUIRE(matcher.Count() == 0);
}

TEST_CASE("Trigger sequence expiry is separate from a failed adjacent step", "[matcher]") {
    ExprEngine expr;
    XData start(1, XData::InOut), done(1, XData::InOut);
    const auto req = expr.NewSignal(&start), ack = expr.NewSignal(&done);
    const std::vector<XSequenceStep> timed = {
        {XSequenceStepKind::Wait, req}, {XSequenceStepKind::Within, ack, 1, 1}};
    const std::vector<XSequenceStep> adjacent = {
        {XSequenceStepKind::Wait, req}, {XSequenceStepKind::Next, ack}};
    PatternMatcher window({&timed}), next({&adjacent});
    start = 1;
    done = 0;
    REQUIRE(window.Advance(expr).started == 1);
    REQUIRE(next.Advance(expr).started == 1);
    start = 0;
    REQUIRE(window.Advance(expr).expired == 0);
    const auto failed = next.Advance(expr);
    REQUIRE(failed.failed == 1);
    REQUIRE(failed.expired == 0);
    const auto expired = window.Advance(expr);
    REQUIRE(expired.expired == 1);
    REQUIRE(expired.failed == 0);
    REQUIRE(window.States().empty());
    REQUIRE(next.States().empty());
}

namespace {

int EqValue(ExprEngine &expr, XData &value, uint64_t expected)
{
    return expr.NewCompare(ExprOp::EQ, expr.NewSignal(&value), expr.NewConst(expected));
}

std::vector<XSequenceStep> KmpSteps(ExprEngine &expr, XData &value,
                                    const std::vector<uint64_t> &pattern,
                                    const std::vector<uint64_t> &fallback)
{
    std::vector<XSequenceStep> steps;
    steps.push_back({XSequenceStepKind::Wait, EqValue(expr, value, pattern.front())});
    for (size_t i = 1; i < pattern.size(); ++i)
        steps.push_back({XSequenceStepKind::KmpNext, EqValue(expr, value, pattern[i]), fallback[i]});
    return steps;
}

struct SampleTotals {
    size_t started = 0;
    size_t completed = 0;
    size_t failed = 0;
    size_t peak_active = 0;
};

SampleTotals RunSamples(PatternMatcher &matcher, ExprEngine &expr, XData &value,
                        const std::vector<unsigned> &samples, bool overlap = false)
{
    SampleTotals totals;
    for (auto sample : samples) {
        value = sample;
        const auto update = matcher.Advance(expr, overlap);
        totals.started += update.started;
        totals.completed += update.completed;
        totals.failed += update.failed;
        if (update.peak_active > totals.peak_active) totals.peak_active = update.peak_active;
    }
    return totals;
}

XTriggerProgram SequenceProgram(std::vector<XSequenceStep> steps, bool overlap)
{
    XTriggerProgram program;
    program.kind = XTriggerProgramKind::Sequence;
    program.steps = std::move(steps);
    program.overlap = overlap;
    return program;
}

} // namespace

TEST_CASE("KMP sequences fall back to the longest matched border", "[matcher][kmp]") {
    ExprEngine expr;
    XData value(8, XData::InOut);
    {
        const auto steps = KmpSteps(expr, value, {1, 2, 1, 2, 3}, {0, 0, 0, 1, 2});
        PatternMatcher matcher({&steps});
        const auto totals = RunSamples(matcher, expr, value, {1, 2, 1, 2, 1, 2, 3});
        REQUIRE(totals.started == 1);
        REQUIRE(totals.completed == 1);
        REQUIRE(totals.failed == 0);
        REQUIRE(totals.peak_active == 1);
        REQUIRE(matcher.States().empty());
    }
    {
        const auto steps = KmpSteps(expr, value, {1, 1, 2}, {0, 0, 1});
        PatternMatcher matcher({&steps});
        const auto totals = RunSamples(matcher, expr, value, {1, 1, 1, 2});
        REQUIRE(totals.started == 1);
        REQUIRE(totals.completed == 1);
        REQUIRE(totals.failed == 0);
        REQUIRE(totals.peak_active == 1);
        REQUIRE(matcher.States().empty());
    }
    {
        const auto steps = KmpSteps(expr, value, {0, 0, 1}, {0, 0, 1});
        PatternMatcher matcher({&steps});
        const auto totals = RunSamples(matcher, expr, value, {0, 0, 0, 1});
        REQUIRE(totals.started == 1);
        REQUIRE(totals.completed == 1);
        REQUIRE(totals.failed == 0);
        REQUIRE(totals.peak_active == 1);
        REQUIRE(matcher.States().empty());
    }
}

TEST_CASE("KMP completion resets without reusing the completing sample", "[matcher][kmp]") {
    ExprEngine expr;
    XData value(8, XData::InOut);
    const auto steps = KmpSteps(expr, value, {1, 1}, {0, 0});
    PatternMatcher matcher({&steps});
    const auto totals = RunSamples(matcher, expr, value, {1, 1, 1});
    REQUIRE(totals.started == 2);
    REQUIRE(totals.completed == 1);
    REQUIRE(totals.failed == 0);
    REQUIRE(totals.peak_active == 1);
    REQUIRE(matcher.States().size() == 1);
    REQUIRE(matcher.States().front().sequence_index == 1);
}

TEST_CASE("KMP mismatches distinguish partial fallback from failure", "[matcher][kmp]") {
    ExprEngine expr;
    XData value(8, XData::InOut);
    {
        const auto steps = KmpSteps(expr, value, {1, 2}, {0, 0});
        PatternMatcher matcher({&steps});
        const auto totals = RunSamples(matcher, expr, value, {1, 0});
        REQUIRE(totals.started == 1);
        REQUIRE(totals.completed == 0);
        REQUIRE(totals.failed == 1);
        REQUIRE(totals.peak_active == 1);
        REQUIRE(matcher.States().empty());
    }
    {
        const auto steps = KmpSteps(expr, value, {1, 1, 2}, {0, 0, 1});
        PatternMatcher matcher({&steps});
        const auto totals = RunSamples(matcher, expr, value, {1, 1, 1});
        REQUIRE(totals.started == 1);
        REQUIRE(totals.completed == 0);
        REQUIRE(totals.failed == 0);
        REQUIRE(totals.peak_active == 1);
        REQUIRE(matcher.States().size() == 1);
        REQUIRE(matcher.States().front().sequence_index == 2);
    }
}

TEST_CASE("Adjacent Next sequences retain restart and overlap behavior", "[matcher]") {
    ExprEngine expr;
    XData value(8, XData::InOut);
    {
        const std::vector<XSequenceStep> steps = {
            {XSequenceStepKind::Wait, EqValue(expr, value, 1)},
            {XSequenceStepKind::Next, EqValue(expr, value, 1)},
            {XSequenceStepKind::Next, EqValue(expr, value, 2)}};
        PatternMatcher matcher({&steps});
        const auto totals = RunSamples(matcher, expr, value, {1, 1, 1, 2, 1, 1, 2});
        REQUIRE(totals.started == 2);
        REQUIRE(totals.completed == 1);
        REQUIRE(totals.failed == 1);
    }
    {
        const std::vector<XSequenceStep> steps = {
            {XSequenceStepKind::Wait, EqValue(expr, value, 1)},
            {XSequenceStepKind::Next, EqValue(expr, value, 1)}};
        PatternMatcher matcher({&steps});
        const auto totals = RunSamples(matcher, expr, value, {1, 1, 1}, true);
        REQUIRE(totals.completed == 2);
        REQUIRE(totals.peak_active == 1);
    }
}

TEST_CASE("Program validation constrains KMP sequences", "[matcher][kmp][validation]") {
    ExprEngine expr;
    const int root = expr.NewConst(1);
    const auto valid_steps = std::vector<XSequenceStep>{
        {XSequenceStepKind::Wait, root},
        {XSequenceStepKind::KmpNext, root, 0}};
    REQUIRE(detail::ProgramValidator::Validate(SequenceProgram(valid_steps, false), expr));

    auto invalid = valid_steps;
    invalid.front().kind = XSequenceStepKind::KmpNext;
    REQUIRE_FALSE(detail::ProgramValidator::Validate(SequenceProgram(invalid, false), expr));

    invalid = valid_steps;
    invalid.back().minimum = 1;
    REQUIRE_FALSE(detail::ProgramValidator::Validate(SequenceProgram(invalid, false), expr));

    invalid = valid_steps;
    invalid.back().maximum = 1;
    REQUIRE_FALSE(detail::ProgramValidator::Validate(SequenceProgram(invalid, false), expr));

    invalid = valid_steps;
    invalid.back().cycles = 1;
    REQUIRE_FALSE(detail::ProgramValidator::Validate(SequenceProgram(invalid, false), expr));

    invalid = valid_steps;
    invalid.push_back({XSequenceStepKind::Next, root});
    REQUIRE_FALSE(detail::ProgramValidator::Validate(SequenceProgram(invalid, false), expr));

    invalid = valid_steps;
    invalid.front().cycles = 1;
    REQUIRE_FALSE(detail::ProgramValidator::Validate(SequenceProgram(invalid, false), expr));

    invalid = valid_steps;
    invalid.back().kind = static_cast<XSequenceStepKind>(99);
    REQUIRE_FALSE(detail::ProgramValidator::Validate(SequenceProgram(invalid, false), expr));

    REQUIRE_FALSE(detail::ProgramValidator::Validate(SequenceProgram(valid_steps, true), expr));

    const auto next_steps = std::vector<XSequenceStep>{
        {XSequenceStepKind::Wait, root},
        {XSequenceStepKind::Next, root}};
    REQUIRE(detail::ProgramValidator::Validate(SequenceProgram(next_steps, false), expr));
    REQUIRE(detail::ProgramValidator::Validate(SequenceProgram(next_steps, true), expr));
}
