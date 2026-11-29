#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "Parameters.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Repository.h"
#include "System.h"
#include "cm/BaseControlMechanism.h"
#include "cm/ControlMechanism.h"
#include "cm/IndirectControlMechanism.h"
#include "cm/ParameterRepairPolicy.h"
#include "cm/SdeFControlMechanism.h"
#include "cm/cf/func/Function.h"
#include "cm/cp/MultipleControlParameter.h"
#include "cm/cp/SingleControlParameter.h"
#include "cm/cr/ControlRange.h"
#include "cm/cu/ControlUpdate.h"

namespace {

bool require(bool condition, const std::string& message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << std::endl;
        return false;
    }
    return true;
}

bool approx_equal(double a, double b, double tol = 1e-12)
{
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tol;
}

adef::Configuration load_json_config(const std::string& json_text,
                                     const std::string& filename)
{
    {
        std::ofstream ofs(filename);
        ofs << json_text;
    }

    adef::Configuration config;
    const bool loaded = config.load_config(filename);
    std::remove(filename.c_str());
    if (!loaded) {
        throw std::runtime_error("Failed to load test configuration: " + filename);
    }
    return config;
}

class TestRepository : public adef::Repository
{
public:
    TestRepository()
    {
        parameters_ = std::make_shared<adef::Parameters>();
    }

    void set_random(std::shared_ptr<adef::Random> random)
    {
        random_ = std::move(random);
    }
};

template<typename T>
class SequenceFunction : public adef::Function<T>
{
public:
    explicit SequenceFunction(std::vector<T> values,
                              std::shared_ptr<std::size_t> call_counter = nullptr) :
        values_(std::move(values)),
        cursor_(0),
        call_counter_(std::move(call_counter))
    {
    }

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override
    {
    }

    T generate() override
    {
        if (call_counter_) {
            ++(*call_counter_);
        }
        const T val = values_.at(cursor_ % values_.size());
        ++cursor_;
        return val;
    }

    void update() override
    {
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:
    std::vector<T> values_;
    std::size_t cursor_;
    std::shared_ptr<std::size_t> call_counter_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<SequenceFunction>(*this);
    }
};

template<typename T>
class ParameterInspectingControlUpdate : public adef::ControlUpdate
{
public:
    ParameterInspectingControlUpdate(std::shared_ptr<std::vector<T>> values,
                                     std::shared_ptr<std::vector<bool>> flags = nullptr) :
        values_(std::move(values)),
        flags_(std::move(flags))
    {
    }

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override
    {
    }

    void update(std::shared_ptr<adef::Repository>,
                std::shared_ptr<adef::BaseControlParameter> parameter,
                std::shared_ptr<adef::BaseFunction>) const override
    {
        auto typed = std::dynamic_pointer_cast<adef::ControlParameter<T>>(parameter);
        if (!typed) {
            return;
        }
        if (values_) {
            values_->clear();
            for (std::size_t idx = 0; idx < typed->number_of_objects(); ++idx) {
                values_->push_back(typed->load(idx));
            }
        }
        if (flags_) {
            flags_->clear();
            for (std::size_t idx = 0; idx < typed->number_of_objects(); ++idx) {
                flags_->push_back(typed->is_already_generated(idx));
            }
        }
    }

private:
    std::shared_ptr<std::vector<T>> values_;
    std::shared_ptr<std::vector<bool>> flags_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ParameterInspectingControlUpdate>(*this);
    }
};

class ResetTrackingMultipleControlParameter : public adef::RealMultipleControlParameter
{
public:
    explicit ResetTrackingMultipleControlParameter(std::shared_ptr<std::size_t> reset_count) :
        reset_count_(std::move(reset_count))
    {
    }

    void reset_already_generated(std::size_t index) override
    {
        if (reset_count_) {
            ++(*reset_count_);
        }
        adef::RealMultipleControlParameter::reset_already_generated(index);
    }

private:
    std::shared_ptr<std::size_t> reset_count_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ResetTrackingMultipleControlParameter>(*this);
    }
};

template<typename ExceptionT, typename Fn>
bool expect_throws(Fn&& fn, const std::string& message)
{
    try {
        fn();
    }
    catch (const ExceptionT&) {
        return true;
    }
    catch (const std::exception& ex) {
        std::cerr << "FAIL: " << message << " (unexpected exception: " << ex.what() << ")" << std::endl;
        return false;
    }
    std::cerr << "FAIL: " << message << " (did not throw)" << std::endl;
    return false;
}

std::string make_real_cm_json(const std::string& range_json,
                              const std::string& policy_field,
                              const std::string& param_json,
                              const std::string& fn_json,
                              const std::string& updates_json = "[]",
                              const std::string& cm_class = "RealControlMechanism")
{
    return std::string("{") +
           "\"classname\":\"" + cm_class + "\"," +
           (policy_field.empty() ? "" : (policy_field + ",")) +
           "\"ControlRange\":" + range_json + "," +
           "\"ControlParameter\":" + param_json + "," +
           "\"ControlFunction\":{\"classname\":\"SingleControlFunction\",\"Function\":" + fn_json + "}," +
           "\"ControlSelection\":{\"classname\":\"NonInfoControlSelection\"}," +
           "\"ControlUpdate\":" + updates_json +
           "}";
}

std::string make_int_cm_json(const std::string& range_json,
                             const std::string& policy_field,
                             const std::string& param_json,
                             const std::string& fn_json,
                             const std::string& updates_json = "[]")
{
    return std::string("{") +
           "\"classname\":\"IntegerControlMechanism\"," +
           (policy_field.empty() ? "" : (policy_field + ",")) +
           "\"ControlRange\":" + range_json + "," +
           "\"ControlParameter\":" + param_json + "," +
           "\"ControlFunction\":{\"classname\":\"SingleControlFunction\",\"Function\":" + fn_json + "}," +
           "\"ControlSelection\":{\"classname\":\"NonInfoControlSelection\"}," +
           "\"ControlUpdate\":" + updates_json +
           "}";
}

std::string make_real_indirect_cm_json(const std::string& range_json,
                                       const std::string& policy_field,
                                       const std::string& param_json,
                                       const std::string& leaf_fn_json,
                                       const std::string& updates_json = "[]")
{
    return std::string("{") +
           "\"classname\":\"RealIndirectControlMechanism\"," +
           (policy_field.empty() ? "" : (policy_field + ",")) +
           "\"ControlRange\":" + range_json + "," +
           "\"ControlParameter\":" + param_json + "," +
           "\"ControlSelection\":{\"classname\":\"NonInfoControlSelection\"}," +
           "\"ControlUpdate\":" + updates_json + "," +
           "\"ControlMechanism\":{" +
               "\"classname\":\"RealControlControlMechanism\"," +
               "\"ControlRange\":{\"classname\":\"RealControlControlRange\"}," +
               "\"ControlParameter\":{\"classname\":\"RealControlSingleControlParameter\"}," +
               "\"ControlFunction\":{\"classname\":\"SingleControlFunction\",\"Function\":{" +
                   "\"classname\":\"RealControlConstantFunction\"," +
                   "\"object\":" + leaf_fn_json +
               "}}," +
               "\"ControlSelection\":{\"classname\":\"NonInfoControlSelection\"}," +
               "\"ControlUpdate\":[]" +
           "}" +
           "}";
}

// ============================================================================
// 1. ControlParameter decoupling, standalone storage, metadata, and clone()
// ============================================================================
bool test_control_parameter_decoupling_and_standalone()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    auto init_calls = std::make_shared<std::size_t>(0);
    pm.register_type("CountInitFn", std::make_shared<SequenceFunction<double>>(
        std::vector<double>{0.25, 0.75}, init_calls));

    auto repos = std::make_shared<TestRepository>();

    // Standalone SingleControlParameter with Function initial_value:
    // init(repos) must be a no-op and must NOT invoke Function::generate()
    {
        auto cfg = load_json_config(R"({
            "classname": "RealSingleControlParameter",
            "initial_value": { "classname": "CountInitFn" }
        })", "test_i6_single_standalone.json");
        auto proto = adef::make_and_setup_type<adef::RealSingleControlParameter>(cfg, pm);
        auto a = proto->clone();
        auto b = proto->clone();

        if (!require(!a->constant_initial_value().has_value() &&
                         a->initial_value_function() != nullptr &&
                         a->initial_value_function() != b->initial_value_function(),
                     "SingleControlParameter must expose metadata and deep-clone initial_value_function")) {
            return false;
        }

        a->init(repos);
        if (!require(*init_calls == 0,
                     "Standalone SingleControlParameter::init(repos) must NOT execute Function::generate()")) {
            return false;
        }

        // Verify set_initial_object keeps already_generated false, while save sets it true
        a->set_initial_object(0.42, 0);
        if (!require(approx_equal(a->load(0), 0.42) && !a->is_already_generated(0) &&
                         approx_equal(b->load(0), 0.0),
                     "set_initial_object must store value without setting already_generated or mutating clone")) {
            return false;
        }
        a->save(0.84, 0);
        if (!require(approx_equal(a->load(0), 0.84) && a->is_already_generated(0),
                     "save() must update stored value and mark already_generated true")) {
            return false;
        }
    }

    // Standalone MultipleControlParameter with Function initial_value & constant initial_value
    {
        auto cfg = load_json_config(R"({
            "classname": "RealMultipleControlParameter",
            "number_of_objects": 3,
            "initial_value": { "classname": "CountInitFn" }
        })", "test_i6_multi_standalone.json");
        auto proto = adef::make_and_setup_type<adef::RealMultipleControlParameter>(cfg, pm);
        auto a = proto->clone();
        auto b = proto->clone();

        a->init(repos);
        if (!require(*init_calls == 0 &&
                         a->initial_value_function() != nullptr &&
                         a->initial_value_function() != b->initial_value_function(),
                     "Standalone MultipleControlParameter::init(repos) must NOT execute Function::generate()")) {
            return false;
        }

        a->set_initial_object(0.33, 1);
        if (!require(approx_equal(a->load(1), 0.33) && !a->is_already_generated(1) &&
                         approx_equal(b->load(1), 0.0),
                     "MultipleControlParameter::set_initial_object must isolate slots and clones")) {
            return false;
        }

        auto const_cfg = load_json_config(R"({
            "classname": "IntegerMultipleControlParameter",
            "number_of_objects": 2,
            "initial_value": 7
        })", "test_i6_int_const_cp.json");
        auto int_cp = adef::make_and_setup_type<adef::IntegerMultipleControlParameter>(const_cfg, pm);
        if (!require(int_cp->constant_initial_value().has_value() &&
                         *int_cp->constant_initial_value() == 7 &&
                         int_cp->initial_value_function() == nullptr &&
                         int_cp->load(0) == 7 && int_cp->load(1) == 7 &&
                         !int_cp->is_already_generated(0),
                     "IntegerMultipleControlParameter must parse and store constant initial_value metadata")) {
            return false;
        }
    }

    // Non-arithmetic specializations return nullopt/nullptr and support set_initial_object
    {
        auto cfg = load_json_config(R"({
            "classname": "RealControlSingleControlParameter"
        })", "test_i6_ctrl_single_cp.json");
        auto ctrl_cp = adef::make_and_setup_type<adef::RealControlSingleControlParameter>(cfg, pm);
        if (!require(!ctrl_cp->constant_initial_value().has_value() &&
                         ctrl_cp->initial_value_function() == nullptr,
                     "Non-arithmetic ControlParameter must expose empty initial_value metadata")) {
            return false;
        }
    }

    // Invalid initial_value JSON types fail fast in ControlParameter::setup()
    const std::vector<std::string> bad_cp_jsons = {
        R"({"classname":"RealSingleControlParameter","initial_value":"bad"})",
        R"({"classname":"RealSingleControlParameter","initial_value":true})",
        R"({"classname":"RealSingleControlParameter","initial_value":[0.5]})",
        R"({"classname":"RealSingleControlParameter","initial_value":{"classname":"IntegerConstantFunction","object":1}})",
        R"({"classname":"IntegerSingleControlParameter","initial_value":1.5})",
        R"({"classname":"RealMultipleControlParameter","number_of_objects":2,"initial_value":"bad"})",
        R"({"classname":"IntegerMultipleControlParameter","number_of_objects":2,"initial_value":2.5})"
    };
    for (std::size_t idx = 0; idx < bad_cp_jsons.size(); ++idx) {
        auto cfg = load_json_config(bad_cp_jsons[idx], "test_i6_bad_cp_" + std::to_string(idx) + ".json");
        if (!expect_throws<std::invalid_argument>(
                [&]() { (void)adef::make_and_setup_type<adef::BaseControlParameter>(cfg, pm); },
                "Invalid ControlParameter initial_value JSON must throw std::invalid_argument: " + bad_cp_jsons[idx])) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 2. Policy parsing & ControlRange compatibility fail-fast during setup()
// ============================================================================
bool test_repair_policy_setup_validation_and_compatibility()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    const std::string closed_01 = R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})";
    const std::string half_open_lo = R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"lower_inclusive":false})";
    const std::string half_open_hi = R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"upper_inclusive":false})";
    const std::string open_01 = R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"lower_inclusive":false,"upper_inclusive":false})";
    const std::string one_sided_lo_closed = R"({"classname":"RealControlRange","lower_bound":0.0})";
    const std::string one_sided_lo_open = R"({"classname":"RealControlRange","lower_bound":0.0,"lower_inclusive":false})";
    const std::string one_sided_hi_closed = R"({"classname":"RealControlRange","upper_bound":1.0})";
    const std::string one_sided_hi_open = R"({"classname":"RealControlRange","upper_bound":1.0,"upper_inclusive":false})";
    const std::string unbounded = R"({"classname":"RealControlRange"})";
    const std::string shifted_04_10 = R"({"classname":"RealControlRange","lower_bound":0.4,"upper_bound":1.0})";
    const std::string shrunk_00_09 = R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":0.9})";
    const std::string wide_neg1_2 = R"({"classname":"RealControlRange","lower_bound":-1.0,"upper_bound":2.0})";
    const std::string real_param = R"({"classname":"RealSingleControlParameter"})";
    const std::string real_fn = R"({"classname":"RealConstantFunction","object":0.5})";

    // Invalid policy syntax/names/types
    const std::vector<std::string> invalid_policy_fields = {
        R"("repair_policy":"unknown")",
        R"("repair_policy":"")",
        R"("repair_policy":123)",
        R"("repair_policy":true)",
        R"("repair_policy":[])",
        R"("repair_policy":{})",
        R"("repair_policy":{"lower":"resample"})",
        R"("repair_policy":{"upper":"clamp"})",
        R"("repair_policy":{"lower":"fractional","upper":"clamp"})",
        R"("repair_policy":{"lower":"reflect","upper":"resample"})",
        R"("repair_policy":{"lower":1,"upper":"clamp"})",
        R"("repair_policy":{"lower":"resample","upper":"invalid"})"
    };
    for (std::size_t i = 0; i < invalid_policy_fields.size(); ++i) {
        auto cfg = load_json_config(
            make_real_cm_json(closed_01, invalid_policy_fields[i], real_param, real_fn),
            "test_i6_bad_pol_" + std::to_string(i) + ".json");
        if (!expect_throws<std::invalid_argument>(
                [&]() { (void)adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm); },
                "Invalid repair_policy JSON must throw std::invalid_argument: " + invalid_policy_fields[i])) {
            return false;
        }
    }

    // Incompatible (policy, range) pairs on RealControlMechanism
    const std::vector<std::pair<std::string, std::string>> incompatible_real_pairs = {
        // clamp vs open endpoints or unbounded
        { R"("repair_policy":"clamp")", half_open_lo },
        { R"("repair_policy":"clamp")", half_open_hi },
        { R"("repair_policy":"clamp")", open_01 },
        { R"("repair_policy":"clamp")", one_sided_lo_open },
        { R"("repair_policy":"clamp")", one_sided_hi_open },
        { R"("repair_policy":"clamp")", unbounded },
        // fractional vs ranges not containing [0, 1)
        { R"("repair_policy":"fractional")", half_open_lo },
        { R"("repair_policy":"fractional")", open_01 },
        { R"("repair_policy":"fractional")", shifted_04_10 },
        { R"("repair_policy":"fractional")", shrunk_00_09 },
        { R"("repair_policy":"fractional")", one_sided_lo_open },
        { R"("repair_policy":"fractional")", R"({"classname":"RealControlRange","upper_bound":0.5})" },
        // reflect vs open or unbounded or one-sided
        { R"("repair_policy":"reflect")", half_open_lo },
        { R"("repair_policy":"reflect")", half_open_hi },
        { R"("repair_policy":"reflect")", open_01 },
        { R"("repair_policy":"reflect")", one_sided_lo_closed },
        { R"("repair_policy":"reflect")", one_sided_hi_closed },
        { R"("repair_policy":"reflect")", unbounded },
        // asymmetric clamp targeting open or unbounded endpoint
        { R"("repair_policy":{"lower":"clamp","upper":"resample"})", half_open_lo },
        { R"("repair_policy":{"lower":"clamp","upper":"resample"})", one_sided_hi_closed },
        { R"("repair_policy":{"lower":"clamp","upper":"resample"})", unbounded },
        { R"("repair_policy":{"lower":"resample","upper":"clamp"})", half_open_hi },
        { R"("repair_policy":{"lower":"resample","upper":"clamp"})", one_sided_lo_closed },
        { R"("repair_policy":{"lower":"resample","upper":"clamp"})", unbounded },
        { R"("repair_policy":{"lower":"clamp","upper":"clamp"})", one_sided_lo_closed }
    };
    for (std::size_t i = 0; i < incompatible_real_pairs.size(); ++i) {
        const auto& p = incompatible_real_pairs[i];
        auto cfg = load_json_config(
            make_real_cm_json(p.second, p.first, real_param, real_fn),
            "test_i6_incompat_real_" + std::to_string(i) + ".json");
        if (!expect_throws<std::invalid_argument>(
                [&]() { (void)adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm); },
                "Incompatible real policy+range must throw std::invalid_argument: " + p.first + " / " + p.second)) {
            return false;
        }
        // Also verify IndirectControlMechanism rejects the exact same combination
        auto ind_cfg = load_json_config(
            make_real_indirect_cm_json(p.second, p.first, real_param, real_fn),
            "test_i6_incompat_ind_" + std::to_string(i) + ".json");
        if (!expect_throws<std::invalid_argument>(
                [&]() { (void)adef::make_and_setup_type<adef::RealIndirectControlMechanism>(ind_cfg, pm); },
                "Incompatible indirect policy+range must throw std::invalid_argument: " + p.first + " / " + p.second)) {
            return false;
        }
    }

    // Compatible (policy, range) pairs on RealControlMechanism
    const std::vector<std::pair<std::string, std::string>> compatible_real_pairs = {
        { "", unbounded },
        { R"("repair_policy":null)", closed_01 },
        { R"("repair_policy":"resample")", open_01 },
        { R"("repair_policy":"resample")", unbounded },
        { R"("repair_policy":"clamp")", closed_01 },
        { R"("repair_policy":"clamp")", one_sided_lo_closed },
        { R"("repair_policy":"clamp")", one_sided_hi_closed },
        { R"("repair_policy":"fractional")", closed_01 },
        { R"("repair_policy":"fractional")", half_open_hi },
        { R"("repair_policy":"fractional")", wide_neg1_2 },
        { R"("repair_policy":"fractional")", one_sided_lo_closed },
        { R"("repair_policy":"fractional")", one_sided_hi_closed },
        { R"("repair_policy":"fractional")", one_sided_hi_open },
        { R"("repair_policy":"fractional")", unbounded },
        { R"("repair_policy":"reflect")", closed_01 },
        { R"("repair_policy":{"lower":"resample","upper":"clamp"})", half_open_lo },
        { R"("repair_policy":{"lower":"resample","upper":"clamp"})", one_sided_hi_closed },
        { R"("repair_policy":{"lower":"clamp","upper":"resample"})", half_open_hi },
        { R"("repair_policy":{"lower":"clamp","upper":"resample"})", one_sided_lo_closed },
        { R"("repair_policy":{"lower":"resample","upper":"resample"})", unbounded },
        { R"("repair_policy":{"lower":"clamp","upper":"clamp"})", closed_01 }
    };
    for (std::size_t i = 0; i < compatible_real_pairs.size(); ++i) {
        const auto& p = compatible_real_pairs[i];
        auto cfg = load_json_config(
            make_real_cm_json(p.second, p.first, real_param, real_fn),
            "test_i6_compat_real_" + std::to_string(i) + ".json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        if (!require(cm != nullptr,
                     "Expected compatible real policy+range to succeed: " + p.first + " / " + p.second)) {
            return false;
        }
    }

    // IntegerControlMechanism compatibility checks (fractional must fail fast; open endpoints fail fast for clamp/reflect)
    const std::string int_closed = R"({"classname":"IntegerControlRange","lower_bound":0,"upper_bound":5})";
    const std::string int_open_lo = R"({"classname":"IntegerControlRange","lower_bound":0,"upper_bound":5,"lower_inclusive":false})";
    const std::string int_unbounded = R"({"classname":"IntegerControlRange"})";
    const std::string int_param = R"({"classname":"IntegerSingleControlParameter"})";
    const std::string int_fn = R"({"classname":"IntegerConstantFunction","object":2})";
    const std::vector<std::pair<std::string, std::string>> incompat_int_pairs = {
        { R"("repair_policy":"fractional")", int_closed },
        { R"("repair_policy":"clamp")", int_open_lo },
        { R"("repair_policy":"clamp")", int_unbounded },
        { R"("repair_policy":"reflect")", int_open_lo },
        { R"("repair_policy":"reflect")", int_unbounded }
    };
    for (std::size_t i = 0; i < incompat_int_pairs.size(); ++i) {
        auto cfg = load_json_config(
            make_int_cm_json(incompat_int_pairs[i].second, incompat_int_pairs[i].first, int_param, int_fn),
            "test_i6_incompat_int_" + std::to_string(i) + ".json");
        if (!expect_throws<std::invalid_argument>(
                [&]() { (void)adef::make_and_setup_type<adef::IntegerControlMechanism>(cfg, pm); },
                "Incompatible integer policy+range must throw std::invalid_argument")) {
            return false;
        }
    }

    // Non-arithmetic ControlMechanism rejects numeric repair policies, accepts resample/omitted
    for (const std::string& pol : { R"("repair_policy":"clamp")",
                                    R"("repair_policy":"fractional")",
                                    R"("repair_policy":"reflect")",
                                    R"("repair_policy":{"lower":"resample","upper":"clamp"})" }) {
        const std::string json = std::string("{") +
            "\"classname\":\"RealControlControlMechanism\"," +
            pol + "," +
            "\"ControlRange\":{\"classname\":\"RealControlControlRange\"}," +
            "\"ControlParameter\":{\"classname\":\"RealControlSingleControlParameter\"}," +
            "\"ControlFunction\":{\"classname\":\"SingleControlFunction\",\"Function\":{"
                "\"classname\":\"RealControlConstantFunction\","
                "\"object\":{\"classname\":\"RealConstantFunction\",\"object\":0.5}"
            "}}," +
            "\"ControlSelection\":{\"classname\":\"NonInfoControlSelection\"}," +
            "\"ControlUpdate\":[]" +
            "}";
        auto cfg = load_json_config(json, "test_i6_nonarith_bad.json");
        if (!expect_throws<std::invalid_argument>(
                [&]() { (void)adef::make_and_setup_type<adef::RealControlControlMechanism>(cfg, pm); },
                "Non-arithmetic ControlMechanism must reject numeric repair_policy: " + pol)) {
            return false;
        }
    }

    // Out-of-range constant initial_value MUST STILL fail fast regardless of repair_policy
    for (const std::string& pol : { R"("repair_policy":"resample")",
                                    R"("repair_policy":"clamp")",
                                    R"("repair_policy":"fractional")",
                                    R"("repair_policy":"reflect")" }) {
        auto cfg = load_json_config(
            make_real_cm_json(
                closed_01,
                pol,
                R"({"classname":"RealSingleControlParameter","initial_value":1.5})",
                real_fn),
            "test_i6_const_oob.json");
        if (!expect_throws<std::invalid_argument>(
                [&]() { (void)adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm); },
                "Out-of-range constant initial_value must fail fast even with repair_policy: " + pol)) {
            return false;
        }
    }

    // Omitted initial_value with lower_bound > 0 (DEPD/jDE style) remains valid across compatible policies
    for (const std::string& pol : { "", R"("repair_policy":"clamp")", R"("repair_policy":"reflect")" }) {
        auto cfg = load_json_config(
            make_real_cm_json(shifted_04_10, pol, real_param, real_fn),
            "test_i6_omitted_init.json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        cm->init(repos);
    }

    // set_repair_policy strong exception safety
    {
        auto cfg = load_json_config(
            make_real_cm_json(half_open_lo, "", real_param, real_fn),
            "test_i6_set_pol_safety.json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        if (!require(cm->repair_policy() == adef::ParameterRepairPolicy::resample(),
                     "Default repair_policy must be resample")) {
            return false;
        }
        if (!expect_throws<std::invalid_argument>(
                [&]() { cm->set_repair_policy(adef::ParameterRepairPolicy::clamp()); },
                "set_repair_policy(clamp) on (0.0, 1.0] must fail fast")) {
            return false;
        }
        if (!require(cm->repair_policy() == adef::ParameterRepairPolicy::resample(),
                     "Failed set_repair_policy must leave prior policy unchanged")) {
            return false;
        }
        const auto jade_policy = adef::ParameterRepairPolicy::asymmetric(
            adef::BoundRepairAction::Resample, adef::BoundRepairAction::Clamp);
        cm->set_repair_policy(jade_policy);
        if (!require(cm->repair_policy() == jade_policy,
                     "Compatible set_repair_policy must update stored policy")) {
            return false;
        }

        // Non-asymmetric ParameterRepairPolicy equality ignores unused lower/upper action fields
        adef::ParameterRepairPolicy raw_clamp;
        raw_clamp.kind = adef::RepairPolicyKind::Clamp;
        if (!require(raw_clamp == adef::ParameterRepairPolicy::clamp() &&
                         !(raw_clamp != adef::ParameterRepairPolicy::clamp()),
                     "Non-asymmetric ParameterRepairPolicy::operator== must ignore unused side actions")) {
            return false;
        }
    }

    // Incompatible component classnames in ControlMechanism / IndirectControlMechanism fail fast in setup()
    {
        const std::vector<std::string> bad_component_jsons = {
            R"({
                "classname":"RealControlMechanism",
                "ControlRange":{"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0},
                "ControlParameter":{"classname":"RealSingleControlParameter"},
                "ControlFunction":{"classname":"NonInfoControlSelection"},
                "ControlSelection":{"classname":"NonInfoControlSelection"},
                "ControlUpdate":[]
            })",
            R"({
                "classname":"RealControlMechanism",
                "ControlRange":{"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0},
                "ControlParameter":{"classname":"RealSingleControlParameter"},
                "ControlFunction":{"classname":"SingleControlFunction","Function":{"classname":"RealConstantFunction","object":0.5}},
                "ControlSelection":{"classname":"SingleControlFunction","Function":{"classname":"RealConstantFunction","object":0.5}},
                "ControlUpdate":[]
            })",
            R"({
                "classname":"RealControlMechanism",
                "ControlRange":{"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0},
                "ControlParameter":{"classname":"RealSingleControlParameter"},
                "ControlFunction":{"classname":"SingleControlFunction","Function":{"classname":"RealConstantFunction","object":0.5}},
                "ControlSelection":{"classname":"NonInfoControlSelection"},
                "ControlUpdate":[{"classname":"NonInfoControlSelection"}]
            })",
            R"({
                "classname":"RealIndirectControlMechanism",
                "ControlRange":{"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0},
                "ControlParameter":{"classname":"RealSingleControlParameter"},
                "ControlSelection":{"classname":"NonInfoControlSelection"},
                "ControlUpdate":[],
                "ControlMechanism":{"classname":"NonInfoControlSelection"}
            })"
        };
        for (std::size_t idx = 0; idx < bad_component_jsons.size(); ++idx) {
            auto cfg = load_json_config(bad_component_jsons[idx], "test_i6_bad_comp_" + std::to_string(idx) + ".json");
            if (!expect_throws<std::invalid_argument>(
                    [&]() { (void)adef::make_and_setup_type<adef::BaseControlMechanism>(cfg, pm); },
                    "Incompatible component classname in ControlMechanism::setup() must throw std::invalid_argument")) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 3. Unified repair policy execution across generate() and init()
// ============================================================================
bool test_repair_policy_generate_and_init_unified()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    auto captured_real = std::make_shared<std::vector<double>>();
    auto captured_flags = std::make_shared<std::vector<bool>>();
    auto captured_int = std::make_shared<std::vector<int>>();
    auto reset_count = std::make_shared<std::size_t>(0);

    pm.register_type("RealInspectCU",
                     std::make_shared<ParameterInspectingControlUpdate<double>>(captured_real, captured_flags));
    pm.register_type("IntInspectCU",
                     std::make_shared<ParameterInspectingControlUpdate<int>>(captured_int));
    pm.register_type("TrackResetMCP",
                     std::make_shared<ResetTrackingMultipleControlParameter>(reset_count));

    auto repos = std::make_shared<TestRepository>();
    repos->parameters()->store("target_index", std::size_t{0});

    // 3a. Clamp on closed [0.0, 1.0]: unified across init() and generate()
    {
        pm.register_type("ClampInitFn", std::make_shared<SequenceFunction<double>>(
            std::vector<double>{-0.4, 0.25, 1.8, 0.0, 1.0}));
        pm.register_type("ClampGenFn", std::make_shared<SequenceFunction<double>>(
            std::vector<double>{-2.5, 0.6, 3.2}));

        *reset_count = 0;
        auto cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})",
                R"("repair_policy":"clamp")",
                R"({"classname":"TrackResetMCP","number_of_objects":5,"initial_value":{"classname":"ClampInitFn"}})",
                R"({"classname":"ClampGenFn"})",
                R"([{"classname":"RealInspectCU"}])"),
            "test_i6_clamp_real.json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        cm->init(repos);

        if (!require(*reset_count == 0,
                     "ControlMechanism::init() must use set_initial_object without triggering reset_already_generated")) {
            return false;
        }

        cm->update(repos);
        const std::vector<double> expected_init{0.0, 0.25, 1.0, 0.0, 1.0};
        if (!require(captured_real->size() == expected_init.size() &&
                         captured_flags->size() == expected_init.size(),
                     "Clamp init captured unexpected element count")) {
            return false;
        }
        for (std::size_t i = 0; i < expected_init.size(); ++i) {
            if (!require(approx_equal((*captured_real)[i], expected_init[i]) && !(*captured_flags)[i],
                         "Clamp init value/flag mismatch at index " + std::to_string(i))) {
                return false;
            }
        }

        const std::vector<double> expected_gen{0.0, 0.6, 1.0};
        for (std::size_t i = 0; i < expected_gen.size(); ++i) {
            if (i > 0) {
                cm->update(repos);
            }
            const double val = cm->generate(repos);
            if (!require(approx_equal(val, expected_gen[i]),
                         "Clamp generate() mismatch at step " + std::to_string(i))) {
                return false;
            }
        }
    }

    // 3b. Clamp on one-sided closed ranges [0.0, +inf) and (-inf, 5] (int)
    {
        pm.register_type("OneSidedRealFn", std::make_shared<SequenceFunction<double>>(
            std::vector<double>{-3.0, 0.0, 42.5}));
        auto cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0})",
                R"("repair_policy":"clamp")",
                R"({"classname":"RealSingleControlParameter"})",
                R"({"classname":"OneSidedRealFn"})"),
            "test_i6_clamp_onesided_real.json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        cm->init(repos);
        const std::vector<double> expected{0.0, 0.0, 42.5};
        for (std::size_t i = 0; i < expected.size(); ++i) {
            cm->update(repos);
            if (!require(approx_equal(cm->generate(repos), expected[i]),
                         "One-sided lower clamp mismatch at step " + std::to_string(i))) {
                return false;
            }
        }

        pm.register_type("OneSidedIntFn", std::make_shared<SequenceFunction<int>>(
            std::vector<int>{-100, 5, 12}));
        auto int_cfg = load_json_config(
            make_int_cm_json(
                R"({"classname":"IntegerControlRange","upper_bound":5})",
                R"("repair_policy":"clamp")",
                R"({"classname":"IntegerSingleControlParameter"})",
                R"({"classname":"OneSidedIntFn"})"),
            "test_i6_clamp_onesided_int.json");
        auto icm = adef::make_and_setup_type<adef::IntegerControlMechanism>(int_cfg, pm);
        icm->init(repos);
        const std::vector<int> expected_int{-100, 5, 5};
        for (std::size_t i = 0; i < expected_int.size(); ++i) {
            icm->update(repos);
            if (!require(icm->generate(repos) == expected_int[i],
                         "One-sided upper int clamp mismatch at step " + std::to_string(i))) {
                return false;
            }
        }
    }

    // 3c. Declarative fractional policy on plain RealControlMechanism, RealIndirectControlMechanism,
    //     and SdeFControlMechanism override to clamp
    {
        pm.register_type("FracSeqFn", std::make_shared<SequenceFunction<double>>(
            std::vector<double>{1.35, -2.25, 2.0, 0.65, 1.0}));
        auto cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})",
                R"("repair_policy":"fractional")",
                R"({"classname":"RealMultipleControlParameter","number_of_objects":3,"initial_value":{"classname":"FracSeqFn"}})",
                R"({"classname":"FracSeqFn"})",
                R"([{"classname":"RealInspectCU"}])"),
            "test_i6_frac_plain.json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        cm->init(repos);
        cm->update(repos);
        if (!require(captured_real->size() == 3 &&
                         approx_equal((*captured_real)[0], 0.35) &&
                         approx_equal((*captured_real)[1], 0.25) &&
                         approx_equal((*captured_real)[2], 0.0),
                     "Declarative fractional repair mismatch in RealControlMechanism::init()")) {
            return false;
        }
        const std::vector<double> expected_gen{0.35, 0.25, 0.0, 0.65, 1.0};
        for (std::size_t i = 0; i < expected_gen.size(); ++i) {
            if (i > 0) {
                cm->update(repos);
            }
            if (!require(approx_equal(cm->generate(repos), expected_gen[i]),
                         "Declarative fractional repair mismatch in RealControlMechanism::generate() at step " +
                             std::to_string(i))) {
                return false;
            }
        }

        // Half-open [0.0, 1.0) with fractional: 1.0 is out-of-range so repairs to 0.0!
        pm.register_type("FracHalfOpenFn", std::make_shared<SequenceFunction<double>>(
            std::vector<double>{1.0, 1.75, -0.25}));
        auto ho_cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"upper_inclusive":false})",
                R"("repair_policy":"fractional")",
                R"({"classname":"RealSingleControlParameter"})",
                R"({"classname":"FracHalfOpenFn"})"),
            "test_i6_frac_halfopen.json");
        auto ho_cm = adef::make_and_setup_type<adef::RealControlMechanism>(ho_cfg, pm);
        ho_cm->init(repos);
        const std::vector<double> expected_ho{0.0, 0.75, 0.25};
        for (std::size_t i = 0; i < expected_ho.size(); ++i) {
            ho_cm->update(repos);
            const double val = ho_cm->generate(repos);
            if (!require(approx_equal(val, expected_ho[i]) && val >= 0.0 && val < 1.0,
                         "Fractional repair on [0.0, 1.0) mismatch at step " + std::to_string(i))) {
                return false;
            }
        }

        // SdeFControlMechanism explicit override to clamp
        pm.register_type("SdeOverrideFn", std::make_shared<SequenceFunction<double>>(
            std::vector<double>{1.35, -0.5}));
        auto sde_clamp_cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})",
                R"("repair_policy":"clamp")",
                R"({"classname":"RealSingleControlParameter"})",
                R"({"classname":"SdeOverrideFn"})",
                "[]",
                "SdeFControlMechanism"),
            "test_i6_sde_override.json");
        auto sde_clamp = adef::make_and_setup_type<adef::SdeFControlMechanism>(sde_clamp_cfg, pm);
        sde_clamp->init(repos);
        sde_clamp->update(repos);
        const double sde_v1 = sde_clamp->generate(repos);
        sde_clamp->update(repos);
        const double sde_v2 = sde_clamp->generate(repos);
        if (!require(approx_equal(sde_v1, 1.0) && approx_equal(sde_v2, 0.0) &&
                         sde_clamp->repair_policy() == adef::ParameterRepairPolicy::clamp(),
                     "SdeFControlMechanism explicit JSON repair_policy must override default fractional")) {
            return false;
        }
    }

    // 3d. Reflect policy: single-bounce, multi-bounce, degenerate [a, a], extreme doubles & integers
    {
        pm.register_type("ReflectRealFn", std::make_shared<SequenceFunction<double>>(
            std::vector<double>{
                1.25,   // -> 0.75
                -0.25,  // -> 0.25
                -1.25,  // -> 0.75
                2.25,   // -> 0.25
                2.0,    // -> 0.0
                -1.0,   // -> 1.0
                3.0,    // -> 1.0
                0.5,    // -> 0.5 (valid)
                1e100,  // huge multi-bounce (must complete in O(1) and lie in [0, 1])
                -1e100  // huge negative multi-bounce
            }));
        auto cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})",
                R"("repair_policy":"reflect")",
                R"({"classname":"RealMultipleControlParameter","number_of_objects":3,"initial_value":{"classname":"ReflectRealFn"}})",
                R"({"classname":"ReflectRealFn"})",
                R"([{"classname":"RealInspectCU"}])"),
            "test_i6_reflect_real.json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        cm->init(repos);
        cm->update(repos);
        if (!require(captured_real->size() == 3 &&
                         approx_equal((*captured_real)[0], 0.75) &&
                         approx_equal((*captured_real)[1], 0.25) &&
                         approx_equal((*captured_real)[2], 0.75),
                     "Reflect repair mismatch in RealControlMechanism::init()")) {
            return false;
        }

        const std::vector<double> expected_exact{0.75, 0.25, 0.75, 0.25, 0.0, 1.0, 1.0, 0.5};
        for (std::size_t i = 0; i < expected_exact.size(); ++i) {
            if (i > 0) {
                cm->update(repos);
            }
            const double v = cm->generate(repos);
            if (!require(approx_equal(v, expected_exact[i]),
                         "Reflect generate() mismatch at step " + std::to_string(i) + ": got " + std::to_string(v))) {
                return false;
            }
        }
        // Extreme values 1e100, -1e100 must terminate in O(1) and stay strictly in [0, 1]
        for (int k = 0; k < 2; ++k) {
            cm->update(repos);
            const double v = cm->generate(repos);
            if (!require(std::isfinite(v) && v >= 0.0 && v <= 1.0,
                         "Reflect on extreme double value must stay finite and in [0, 1]")) {
                return false;
            }
        }

        // Extreme interval overflow safety: [-1e308, 1e308] (width overflows) and [-1e308, -0.5e308] with x=+1.5e308 (x-L overflows)
        {
            adef::RealControlRange huge_range(-1e308, 1e308);
            SequenceFunction<double> huge_fn({1.5e308, -1.5e308});
            const double r1 = adef::generate_with_repair_policy(huge_fn, huge_range, adef::ParameterRepairPolicy::reflect());
            const double r2 = adef::generate_with_repair_policy(huge_fn, huge_range, adef::ParameterRepairPolicy::reflect());
            if (!require(huge_range.is_valid(r1) && approx_equal(r1, 0.5e308, 1e295) &&
                             huge_range.is_valid(r2) && approx_equal(r2, -0.5e308, 1e295),
                         "Reflect on [-1e308, 1e308] must handle overflowing width safely")) {
                return false;
            }

            adef::RealControlRange neg_huge_range(-1e308, -0.5e308);
            SequenceFunction<double> far_pos_fn({1.5e308});
            const double r3 = adef::generate_with_repair_policy(far_pos_fn, neg_huge_range, adef::ParameterRepairPolicy::reflect());
            if (!require(neg_huge_range.is_valid(r3) && approx_equal(r3, -0.5e308, 1e295),
                         "Reflect with overflowing (x - lower) must stay finite and valid")) {
                return false;
            }

            adef::RealControlRange point_range(0.5, 0.5);
            SequenceFunction<double> point_fn({-10.0, 20.0});
            const double p1 = adef::generate_with_repair_policy(point_fn, point_range, adef::ParameterRepairPolicy::reflect());
            const double p2 = adef::generate_with_repair_policy(point_fn, point_range, adef::ParameterRepairPolicy::reflect());
            if (!require(approx_equal(p1, 0.5) && approx_equal(p2, 0.5),
                         "Reflect on degenerate point interval [0.5, 0.5] must return 0.5")) {
                return false;
            }

            // Subnormal single-bounce near lower bound when period = 2 * width overflows (+Inf)
            const double denorm = std::numeric_limits<double>::denorm_min();
            adef::RealControlRange wide_zero_range(0.0, 1e308);
            SequenceFunction<double> subnormal_fn({-denorm});
            const double sr1 = adef::generate_with_repair_policy(subnormal_fn, wide_zero_range, adef::ParameterRepairPolicy::reflect());
            if (!require(wide_zero_range.is_valid(sr1) && sr1 == denorm,
                         "Reflect of -denorm_min on [0.0, 1e308] must return +denorm_min without jumping to upper")) {
                return false;
            }
            adef::RealControlRange wide_denorm_range(denorm, 1e308);
            SequenceFunction<double> zero_below_denorm_fn({0.0});
            const double sr2 = adef::generate_with_repair_policy(zero_below_denorm_fn, wide_denorm_range, adef::ParameterRepairPolicy::reflect());
            if (!require(wide_denorm_range.is_valid(sr2) && sr2 == 2.0 * denorm,
                         "Reflect of 0.0 on [denorm_min, 1e308] must return 2*denorm_min")) {
                return false;
            }

            // Large value |value| >> |lower| where (value - lower) would absorb lower precision:
            // [0.5, 1.5], period = 2.0, value = 1e16 (exact even integer) -> offset mod 2 = 1.5 -> reflects to 1.0
            adef::RealControlRange shifted_unit_range(0.5, 1.5);
            SequenceFunction<double> large_even_fn({1e16});
            const double lr1 = adef::generate_with_repair_policy(large_even_fn, shifted_unit_range, adef::ParameterRepairPolicy::reflect());
            if (!require(shifted_unit_range.is_valid(lr1) && approx_equal(lr1, 1.0),
                         "Reflect of 1e16 on [0.5, 1.5] must return 1.0 without lower-bound precision absorption")) {
                return false;
            }
        }

        // Integer reflect including INT_MIN / INT_MAX without signed overflow
        {
            const int imin = std::numeric_limits<int>::min();
            const int imax = std::numeric_limits<int>::max();
            pm.register_type("ReflectIntFn", std::make_shared<SequenceFunction<int>>(
                std::vector<int>{0, -3, -4, -7, -8, 6, 9, 10, 13, 3}));
            auto int_cfg = load_json_config(
                make_int_cm_json(
                    R"({"classname":"IntegerControlRange","lower_bound":1,"upper_bound":5})",
                    R"("repair_policy":"reflect")",
                    R"({"classname":"IntegerSingleControlParameter"})",
                    R"({"classname":"ReflectIntFn"})"),
                "test_i6_reflect_int.json");
            auto icm = adef::make_and_setup_type<adef::IntegerControlMechanism>(int_cfg, pm);
            icm->init(repos);
            const std::vector<int> expected_ints{2, 5, 4, 1, 2, 4, 1, 2, 5, 3};
            for (std::size_t i = 0; i < expected_ints.size(); ++i) {
                icm->update(repos);
                const int got = icm->generate(repos);
                if (!require(got == expected_ints[i],
                             "Integer reflect mismatch at step " + std::to_string(i) + ": got " + std::to_string(got))) {
                    return false;
                }
            }

            adef::IntegerControlRange unit_int(0, 1);
            SequenceFunction<int> extreme_int_fn({imin, imin + 1, imax, imax - 1});
            const int e0 = adef::generate_with_repair_policy(extreme_int_fn, unit_int, adef::ParameterRepairPolicy::reflect());
            const int e1 = adef::generate_with_repair_policy(extreme_int_fn, unit_int, adef::ParameterRepairPolicy::reflect());
            const int e2 = adef::generate_with_repair_policy(extreme_int_fn, unit_int, adef::ParameterRepairPolicy::reflect());
            const int e3 = adef::generate_with_repair_policy(extreme_int_fn, unit_int, adef::ParameterRepairPolicy::reflect());
            // On [0, 1], reflection preserves parity: even -> 0 (INT_MIN, INT_MAX - 1), odd -> 1 (INT_MIN + 1, INT_MAX).
            if (!require(e0 == 0 && e1 == 1 && e2 == 1 && e3 == 0,
                         "Integer reflect on INT_MIN/INT_MAX must avoid signed overflow and match exact parity")) {
                return false;
            }

            adef::IntegerControlRange full_neg(imin, 0);
            SequenceFunction<int> pos_to_neg_fn({imax});
            const int fn_res = adef::generate_with_repair_policy(pos_to_neg_fn, full_neg, adef::ParameterRepairPolicy::reflect());
            if (!require(full_neg.is_valid(fn_res) && fn_res == -imax,
                         "Integer reflect into [INT_MIN, 0] must avoid signed overflow")) {
                return false;
            }
        }
    }

    // 3e. Asymmetric policy (JADE/SHADE F on (0.0, 1.0]: lower resample, upper clamp)
    //     on BOTH RealControlMechanism and RealIndirectControlMechanism (init + generate)
    {
        pm.register_type("JadeInitFn", std::make_shared<SequenceFunction<double>>(
            std::vector<double>{-0.3, 0.0, 1.5, 0.0, 0.45}));
        pm.register_type("JadeGenFn", std::make_shared<SequenceFunction<double>>(
            std::vector<double>{0.0, -1.0, 1.7, 0.35, -0.1, 2.2}));

        auto cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"lower_inclusive":false})",
                R"("repair_policy":{"lower":"resample","upper":"clamp"})",
                R"({"classname":"RealMultipleControlParameter","number_of_objects":2,"initial_value":{"classname":"JadeInitFn"}})",
                R"({"classname":"JadeGenFn"})",
                R"([{"classname":"RealInspectCU"}])"),
            "test_i6_jade_cm.json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        cm->init(repos);
        cm->update(repos);
        if (!require(captured_real->size() == 2 &&
                         approx_equal((*captured_real)[0], 1.0) &&
                         approx_equal((*captured_real)[1], 0.45),
                     "Asymmetric {lower:resample, upper:clamp} init() must resample <=0 and clamp >1 to 1.0")) {
            return false;
        }
        const std::vector<double> expected_jade{1.0, 0.35, 1.0};
        for (std::size_t i = 0; i < expected_jade.size(); ++i) {
            if (i > 0) {
                cm->update(repos);
            }
            const double val = cm->generate(repos);
            if (!require(approx_equal(val, expected_jade[i]) && val > 0.0 && val <= 1.0,
                         "Asymmetric generate() mismatch at step " + std::to_string(i))) {
                return false;
            }
        }

        // Same asymmetric policy on RealIndirectControlMechanism
        auto ind_cfg = load_json_config(
            make_real_indirect_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"lower_inclusive":false})",
                R"("repair_policy":{"lower":"resample","upper":"clamp"})",
                R"({"classname":"RealMultipleControlParameter","number_of_objects":2,"initial_value":{"classname":"JadeInitFn"}})",
                R"({"classname":"JadeGenFn"})",
                R"([{"classname":"RealInspectCU"}])"),
            "test_i6_jade_ind.json");
        auto ind_cm = adef::make_and_setup_type<adef::RealIndirectControlMechanism>(ind_cfg, pm);
        ind_cm->init(repos);
        ind_cm->update(repos);
        if (!require(captured_real->size() == 2 &&
                         approx_equal((*captured_real)[0], 1.0) &&
                         approx_equal((*captured_real)[1], 0.45),
                     "IndirectControlMechanism asymmetric init() mismatch")) {
            return false;
        }
        for (std::size_t i = 0; i < expected_jade.size(); ++i) {
            if (i > 0) {
                ind_cm->update(repos);
            }
            const double val = ind_cm->generate(repos);
            if (!require(approx_equal(val, expected_jade[i]),
                         "IndirectControlMechanism asymmetric generate() mismatch at step " + std::to_string(i))) {
                return false;
            }
        }

        // Stochastic Cauchy JADE/SHADE test: strictly > 0.0 and <= 1.0, hits 1.0 via upper clamping
        auto stoch_cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"lower_inclusive":false})",
                R"("repair_policy":{"lower":"resample","upper":"clamp"})",
                R"({"classname":"RealSingleControlParameter"})",
                R"({
                    "classname":"RealCauchyDisFunction",
                    "location":{"classname":"RealConstantFunction","object":0.5},
                    "scale":{"classname":"RealConstantFunction","object":0.5}
                })"),
            "test_i6_jade_cauchy.json");
        auto stoch_cm = adef::make_and_setup_type<adef::RealControlMechanism>(stoch_cfg, pm);
        auto stoch_repos = std::make_shared<TestRepository>();
        stoch_repos->set_random(std::make_shared<adef::Random>(2026u));
        stoch_repos->parameters()->store("target_index", std::size_t{0});
        stoch_cm->init(stoch_repos);
        bool saw_clamped_one = false;
        bool saw_interior = false;
        for (int i = 0; i < 300; ++i) {
            stoch_cm->update_generation(stoch_repos);
            const double f = stoch_cm->generate(stoch_repos);
            if (!require(std::isfinite(f) && f > 0.0 && f <= 1.0,
                         "Stochastic JADE Cauchy value violated (0.0, 1.0]: " + std::to_string(f))) {
                return false;
            }
            if (f == 1.0) {
                saw_clamped_one = true;
            }
            else {
                saw_interior = true;
            }
        }
        if (!require(saw_clamped_one && saw_interior,
                     "Expected JADE Cauchy over (0.0, 1.0] to produce both clamped 1.0 and interior values")) {
            return false;
        }
    }

    // 3f. Bounded resampling cap prevents infinite loops in generate() (direct & indirect) and init()
    {
        auto always_bad_cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})",
                "",
                R"({"classname":"RealSingleControlParameter"})",
                R"({"classname":"RealConstantFunction","object":2.0})"),
            "test_i6_cap_gen.json");
        auto bad_cm = adef::make_and_setup_type<adef::RealControlMechanism>(always_bad_cfg, pm);
        bad_cm->init(repos);
        bad_cm->update(repos);
        if (!expect_throws<std::runtime_error>(
                [&]() { (void)bad_cm->generate(repos); },
                "ControlMechanism::generate() must throw std::runtime_error instead of looping infinitely")) {
            return false;
        }

        auto always_bad_ind_cfg = load_json_config(
            make_real_indirect_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})",
                "",
                R"({"classname":"RealSingleControlParameter"})",
                R"({"classname":"RealConstantFunction","object":2.0})"),
            "test_i6_cap_ind_gen.json");
        auto bad_ind = adef::make_and_setup_type<adef::RealIndirectControlMechanism>(always_bad_ind_cfg, pm);
        bad_ind->init(repos);
        bad_ind->update(repos);
        if (!expect_throws<std::runtime_error>(
                [&]() { (void)bad_ind->generate(repos); },
                "IndirectControlMechanism::generate() must throw std::runtime_error instead of looping infinitely")) {
            return false;
        }

        // Asymmetric policy always violating resampled lower side must also hit retry cap
        auto always_low_cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"lower_inclusive":false})",
                R"("repair_policy":{"lower":"resample","upper":"clamp"})",
                R"({"classname":"RealSingleControlParameter"})",
                R"({"classname":"RealConstantFunction","object":0.0})"),
            "test_i6_cap_asym.json");
        auto bad_asym = adef::make_and_setup_type<adef::RealControlMechanism>(always_low_cfg, pm);
        bad_asym->init(repos);
        bad_asym->update(repos);
        if (!expect_throws<std::runtime_error>(
                [&]() { (void)bad_asym->generate(repos); },
                "Asymmetric resample side must throw std::runtime_error on retry cap exhaustion")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 4. Non-finite (NaN, +Inf, -Inf) handling across all repair policies
// ============================================================================
bool test_non_finite_handling()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    const double nan_val = std::numeric_limits<double>::quiet_NaN();
    const double pos_inf = std::numeric_limits<double>::infinity();
    const double neg_inf = -std::numeric_limits<double>::infinity();

    pm.register_type("NanThenValidFn", std::make_shared<SequenceFunction<double>>(
        std::vector<double>{nan_val, pos_inf, neg_inf, 0.42}));
    pm.register_type("AlwaysNanFn", std::make_shared<SequenceFunction<double>>(
        std::vector<double>{nan_val}));
    pm.register_type("PosInfFn", std::make_shared<SequenceFunction<double>>(
        std::vector<double>{pos_inf}));
    pm.register_type("NegInfFn", std::make_shared<SequenceFunction<double>>(
        std::vector<double>{neg_inf}));

    auto repos = std::make_shared<TestRepository>();
    repos->parameters()->store("target_index", std::size_t{0});

    // 4a. Resample rejects NaN / +/-Inf and accepts subsequent valid finite value
    {
        auto cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})",
                R"("repair_policy":"resample")",
                R"({"classname":"RealSingleControlParameter"})",
                R"({"classname":"NanThenValidFn"})"),
            "test_i6_nan_resample_ok.json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        cm->init(repos);
        cm->update(repos);
        if (!require(approx_equal(cm->generate(repos), 0.42),
                     "Resample policy must reject NaN/+Inf/-Inf and return subsequent finite valid 0.42")) {
            return false;
        }

        // Always-NaN under resample hits retry cap and throws std::runtime_error
        auto bad_cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange"})",
                R"("repair_policy":"resample")",
                R"({"classname":"RealSingleControlParameter"})",
                R"({"classname":"AlwaysNanFn"})"),
            "test_i6_nan_resample_cap.json");
        auto bad_cm = adef::make_and_setup_type<adef::RealControlMechanism>(bad_cfg, pm);
        bad_cm->init(repos);
        bad_cm->update(repos);
        if (!expect_throws<std::runtime_error>(
                [&]() { (void)bad_cm->generate(repos); },
                "Always-NaN generator under unbounded resample must throw std::runtime_error")) {
            return false;
        }
    }

    // 4b. clamp, fractional, reflect, and clamping asymmetric policies fail fast on NaN, +Inf, -Inf
    //     in BOTH generate() and init()
    const std::vector<std::pair<std::string, std::string>> non_resample_policies = {
        { R"("repair_policy":"clamp")", R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})" },
        { R"("repair_policy":"fractional")", R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})" },
        { R"("repair_policy":"reflect")", R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})" },
        { R"("repair_policy":{"lower":"resample","upper":"clamp"})",
          R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"lower_inclusive":false})" },
        { R"("repair_policy":{"lower":"clamp","upper":"resample"})",
          R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0,"upper_inclusive":false})" }
    };
    const std::vector<std::string> non_finite_fns = { "AlwaysNanFn", "PosInfFn", "NegInfFn" };

    for (std::size_t pi = 0; pi < non_resample_policies.size(); ++pi) {
        const auto& pol_entry = non_resample_policies[pi];
        for (const auto& fn_name : non_finite_fns) {
            // generate()
            auto gen_cfg = load_json_config(
                make_real_cm_json(
                    pol_entry.second,
                    pol_entry.first,
                    R"({"classname":"RealSingleControlParameter"})",
                    "{\"classname\":\"" + fn_name + "\"}"),
                "test_i6_nf_gen_" + std::to_string(pi) + "_" + fn_name + ".json");
            auto gen_cm = adef::make_and_setup_type<adef::RealControlMechanism>(gen_cfg, pm);
            gen_cm->init(repos);
            gen_cm->update(repos);
            if (!expect_throws<std::runtime_error>(
                    [&]() { (void)gen_cm->generate(repos); },
                    "Non-finite " + fn_name + " in generate() must fail fast for " + pol_entry.first)) {
                return false;
            }

            // init()
            auto init_cfg = load_json_config(
                make_real_cm_json(
                    pol_entry.second,
                    pol_entry.first,
                    "{\"classname\":\"RealSingleControlParameter\",\"initial_value\":{\"classname\":\"" + fn_name + "\"}}",
                    R"({"classname":"RealConstantFunction","object":0.5})"),
                "test_i6_nf_init_" + std::to_string(pi) + "_" + fn_name + ".json");
            auto init_cm = adef::make_and_setup_type<adef::RealControlMechanism>(init_cfg, pm);
            if (!expect_throws<std::runtime_error>(
                    [&]() { init_cm->init(repos); },
                    "Non-finite " + fn_name + " in init() must fail fast for " + pol_entry.first)) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 5. Same-seed determinism, clone() isolation, and example/SDE.json check
// ============================================================================
bool test_determinism_clone_isolation_and_sde_example()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    const std::vector<std::pair<std::string, std::string>> policies = {
        { "resample", R"("repair_policy":"resample")" },
        { "clamp", R"("repair_policy":"clamp")" },
        { "fractional", R"("repair_policy":"fractional")" },
        { "reflect", R"("repair_policy":"reflect")" }
    };

    for (const auto& entry : policies) {
        auto cfg = load_json_config(
            make_real_cm_json(
                R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":1.0})",
                entry.second,
                R"({
                    "classname":"RealMultipleControlParameter",
                    "number_of_objects":4,
                    "initial_value":{
                        "classname":"RealNormalDisFunction",
                        "mean":{"classname":"RealConstantFunction","object":0.5},
                        "stddev":{"classname":"RealConstantFunction","object":0.8}
                    }
                })",
                R"({
                    "classname":"RealNormalDisFunction",
                    "mean":{"classname":"RealConstantFunction","object":0.5},
                    "stddev":{"classname":"RealConstantFunction","object":0.8}
                })"),
            "test_i6_det_" + entry.first + ".json");

        auto proto = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        auto clone_a = proto->clone();
        auto clone_b = proto->clone();

        auto repos_a = std::make_shared<TestRepository>();
        repos_a->set_random(std::make_shared<adef::Random>(777u));
        auto repos_b = std::make_shared<TestRepository>();
        repos_b->set_random(std::make_shared<adef::Random>(777u));

        clone_a->init(repos_a);
        clone_b->init(repos_b);

        if (!require(clone_a->repair_policy() == proto->repair_policy() &&
                         clone_b->repair_policy() == proto->repair_policy(),
                     "clone() must preserve repair_policy for " + entry.first)) {
            return false;
        }

        // Advance clone_a first, then verify clone_b matches bit-for-bit on same seed
        std::vector<double> seq_a;
        std::vector<double> seq_b;
        for (int gen = 0; gen < 5; ++gen) {
            clone_a->update_generation(repos_a);
            for (std::size_t idx = 0; idx < 4; ++idx) {
                repos_a->parameters()->store("target_index", idx);
                const double val = clone_a->generate(repos_a);
                if (!require(std::isfinite(val) && val >= 0.0 && val <= 1.0,
                             "Value out of [0, 1] for policy " + entry.first)) {
                    return false;
                }
                seq_a.push_back(val);
            }
        }
        for (int gen = 0; gen < 5; ++gen) {
            clone_b->update_generation(repos_b);
            for (std::size_t idx = 0; idx < 4; ++idx) {
                repos_b->parameters()->store("target_index", idx);
                seq_b.push_back(clone_b->generate(repos_b));
            }
        }
        if (!require(seq_a == seq_b,
                     "Same-seed cloned ControlMechanism outputs diverged for policy " + entry.first)) {
            return false;
        }
    }

    // Verify example/SDE.json loads and sets up cleanly with declarative "repair_policy": "fractional"
    {
        adef::Configuration sde_config;
        const std::string sde_path = std::string(ADEF_SOURCE_DIR) + "/example/SDE.json";
        if (!require(sde_config.load_config(sde_path),
                     "Failed to load example/SDE.json from " + sde_path)) {
            return false;
        }
        auto system = adef::make_and_setup_type<adef::System>("System", sde_config, pm);
        if (!require(system != nullptr,
                     "Failed to construct System from example/SDE.json")) {
            return false;
        }
    }

    return true;
}

} // namespace

int main()
{
    if (!test_control_parameter_decoupling_and_standalone()) {
        return 1;
    }
    if (!test_repair_policy_setup_validation_and_compatibility()) {
        return 1;
    }
    if (!test_repair_policy_generate_and_init_unified()) {
        return 1;
    }
    if (!test_non_finite_handling()) {
        return 1;
    }
    if (!test_determinism_clone_isolation_and_sde_example()) {
        return 1;
    }

    std::cout << "All parameter repair policy & ControlParameter decoupling tests passed."
              << std::endl;
    return 0;
}
