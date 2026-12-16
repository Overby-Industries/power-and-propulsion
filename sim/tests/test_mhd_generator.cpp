// Plain-assert sanity tests for the sizing formulas in opp/*.hpp. No test
// framework dependency by design, so `cmake --build . && ctest` works with
// nothing beyond a C++17 compiler.
//
// CI configures with CMAKE_BUILD_TYPE=Release, which defines NDEBUG and would
// turn every assert() below into a no-op -- the suite would pass no matter
// what the models computed. Undefine it before <cassert> so the checks run in
// every build type.
#undef NDEBUG
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "opp/design_point.hpp"
#include "opp/lorentz_thruster.hpp"
#include "opp/mhd_generator.hpp"
#include "opp/solar_wind.hpp"

static bool approxEqual(double a, double b, double relTol = 1e-9) {
  return std::fabs(a - b) <= relTol * std::max(std::fabs(a), std::fabs(b));
}

static void test_hartmann_number_matches_closed_form() {
  opp::MHDGeneratorConfig cfg{};
  cfg.magneticField_T = 2.0;
  cfg.channelLength_m = 0.5;
  cfg.conductivity_Spm = 400.0;
  cfg.dynamicViscosity_Pas = 1.0e-5;
  cfg.channelHeight_m = 0.03;
  cfg.density_kgpm3 = 0.01;
  cfg.velocity_mps = 1000.0;

  opp::MHDGenerator gen(cfg);
  const double expected = 2.0 * 0.5 * std::sqrt(400.0 / 1.0e-5);
  assert(approxEqual(gen.hartmannNumber(), expected));
}

static void test_interaction_parameter_matches_closed_form() {
  opp::MHDGeneratorConfig cfg{};
  cfg.magneticField_T = 1.5;
  cfg.channelLength_m = 0.4;
  cfg.conductivity_Spm = 100.0;
  cfg.density_kgpm3 = 0.01;
  cfg.velocity_mps = 1000.0;
  cfg.dynamicViscosity_Pas = 1.0e-5;
  cfg.channelHeight_m = 0.03;

  opp::MHDGenerator gen(cfg);
  const double expected = 100.0 * 1.5 * 1.5 * 0.4 / (0.01 * 1000.0);
  assert(approxEqual(gen.interactionParameter(), expected));
  // This design point is chosen to land within the paper's target N ~ 1-10.
  assert(gen.interactionParameter() >= 1.0 && gen.interactionParameter() <= 10.0);
}

static void test_effective_conductivity_hall_limits() {
  opp::MHDGeneratorConfig cfg{};
  cfg.conductivity_Spm = 200.0;
  cfg.magneticField_T = 1.0;
  cfg.channelLength_m = 0.3;
  cfg.channelHeight_m = 0.02;
  cfg.density_kgpm3 = 0.01;
  cfg.velocity_mps = 500.0;
  cfg.dynamicViscosity_Pas = 1.0e-5;

  opp::MHDGenerator gen(cfg);
  // beta = 0: no Hall drift, full conductivity available.
  assert(approxEqual(gen.effectiveConductivity(0.0), 200.0));
  // Large beta: current is deflected sideways, useful conductivity collapses.
  assert(gen.effectiveConductivity(50.0) < gen.effectiveConductivity(1.0));
  assert(gen.effectiveConductivity(50.0) < 1.0);
}

static void test_lorentz_thrust_scales_with_current_and_field() {
  opp::LorentzThrusterConfig cfg{};
  cfg.currentDensity_Apm2 = 1.0e4;
  cfg.magneticField_T = 1.0;
  cfg.crossSectionArea_m2 = 0.003;
  cfg.channelLength_m = 0.4;

  opp::LorentzThruster baseline(cfg);
  const double baselineThrust = baseline.thrust_N();

  opp::LorentzThrusterConfig doubledField = cfg;
  doubledField.magneticField_T = 2.0;
  opp::LorentzThruster doubled(doubledField);

  // f = J x B is linear in B, so doubling B should double the thrust.
  assert(approxEqual(doubled.thrust_N(), 2.0 * baselineThrust));
}

static void test_solar_wind_power_is_trickle_scale() {
  opp::SolarWindConfig cfg{};
  cfg.numberDensity_per_m3 = 7.0e6;
  cfg.velocity_mps = 400000.0;
  cfg.collectorArea_m2 = 100.0;
  cfg.collectionEfficiency = 0.3;
  cfg.particleMass_kg = opp::kProtonMass_kg;

  opp::SolarWindCollector collector(cfg);

  // Dynamic pressure should land in the realistic 1-3 nPa band the paper
  // cites for 1 AU.
  const double q_nPa = collector.dynamicPressure_Pa() * 1.0e9;
  assert(q_nPa > 0.5 && q_nPa < 5.0);

  // A 100 m^2 collector at these parameters should deliver microwatts, not
  // watts -- if this ever comes out >= 1 W, something in the model (or the
  // inputs) is off by orders of magnitude.
  assert(collector.availablePower_W() < 1.0);
}

static const opp::TargetCheck& checkNamed(const opp::TargetReport& r, const char* name) {
  for (const opp::TargetCheck& c : r.checks) {
    if (std::strcmp(c.name, name) == 0) return c;
  }
  std::fprintf(stderr, "no target check named %s\n", name);
  assert(false && "unknown target check");
  return r.checks[0];
}

static std::size_t failCount(const opp::TargetReport& r) {
  std::size_t n = 0;
  for (const opp::TargetCheck& c : r.checks) {
    if (!c.pass()) ++n;
  }
  return n;
}

static void test_benchtop_candidate_meets_every_target() {
  const opp::TargetReport r = opp::checkAgainstTargets(opp::benchtopCandidate());
  for (const opp::TargetCheck& c : r.checks) {
    if (!c.pass()) std::fprintf(stderr, "benchtop candidate misses: %s = %g\n", c.name, c.value);
  }
  assert(r.allPass());
}

static void test_design_point_feeds_the_generator_unchanged() {
  const opp::DesignPoint p = opp::benchtopCandidate();
  const opp::MHDGeneratorConfig cfg = p.generatorConfig();
  assert(cfg.magneticField_T == p.magneticField_T);
  assert(cfg.channelLength_m == p.channelLength_m);
  assert(cfg.channelHeight_m == p.channelHeight_m);
  assert(cfg.conductivity_Spm == p.conductivity_Spm);
  assert(cfg.density_kgpm3 == p.density_kgpm3);
  assert(cfg.velocity_mps == p.velocity_mps);
  assert(cfg.dynamicViscosity_Pas == p.dynamicViscosity_Pas);
  assert(approxEqual(p.crossSectionArea_m2(), p.channelHeight_m * p.channelWidth_m));

  // The report's non-dimensional values are the generator's own, not a
  // second copy of the formulas that could drift.
  const opp::MHDGenerator gen(cfg);
  const opp::TargetReport r = opp::checkAgainstTargets(p);
  assert(checkNamed(r, "Hartmann number Ha").value == gen.hartmannNumber());
  assert(checkNamed(r, "Interaction parameter N").value == gen.interactionParameter());
  assert(checkNamed(r, "Magnetic Reynolds Rm").value == gen.magneticReynoldsNumber());
  assert(approxEqual(checkNamed(r, "Electrode current density (A/cm^2)").value,
                     gen.estimatedCurrentDensity_Apm2(p.hallParameter) / 1.0e4));
}

static void test_target_bounds_are_inclusive() {
  const opp::TargetCheck atMin{"x", "1-10", 1.0, 1.0, 10.0};
  const opp::TargetCheck atMax{"x", "1-10", 10.0, 1.0, 10.0};
  const opp::TargetCheck below{"x", "1-10", 0.999, 1.0, 10.0};
  const opp::TargetCheck above{"x", "1-10", 10.001, 1.0, 10.0};
  assert(atMin.pass() && atMax.pass());
  assert(!below.pass() && !above.pass());
}

static void test_each_geometry_range_catches_its_own_miss() {
  // Moving one geometry input out of its range fails that range's check.
  // (It may also move a non-dimensional group; those are tested separately.)
  struct Case {
    const char* check;
    double opp::DesignPoint::*field;
    double badValue;
  };
  const Case cases[] = {
      {"Magnetic field B (T)", &opp::DesignPoint::magneticField_T, 3.5},
      {"Channel length L (m)", &opp::DesignPoint::channelLength_m, 0.1},
      {"Electrode gap h (m)", &opp::DesignPoint::channelHeight_m, 0.06},
      {"Channel width w (m)", &opp::DesignPoint::channelWidth_m, 0.2},
      {"Conductivity sigma (S/m)", &opp::DesignPoint::conductivity_Spm, 50.0},
  };
  for (const Case& c : cases) {
    opp::DesignPoint p = opp::benchtopCandidate();
    p.*c.field = c.badValue;
    const opp::TargetReport r = opp::checkAgainstTargets(p);
    assert(!checkNamed(r, c.check).pass());
    assert(!r.allPass());
  }
}

static void test_non_dimensional_targets_catch_bad_physics() {
  // Too fast a flow for this field: N drops below 1 (field too weak to
  // extract useful work), and Rm rises past where B can still be treated as
  // externally imposed.
  {
    opp::DesignPoint p = opp::benchtopCandidate();
    p.velocity_mps = 1.0e4;  // N = 0.9, Rm = 0.50
    const opp::TargetReport r = opp::checkAgainstTargets(p);
    assert(!checkNamed(r, "Interaction parameter N").pass());
    assert(!checkNamed(r, "Magnetic Reynolds Rm").pass());
  }
  // A dense working fluid chokes the interaction: N << 1.
  {
    opp::DesignPoint p = opp::benchtopCandidate();
    p.density_kgpm3 = 1.0;
    const opp::TargetReport r = opp::checkAgainstTargets(p);
    assert(!checkNamed(r, "Interaction parameter N").pass());
    assert(failCount(r) == 1);
  }
  // A very thin fluid makes N far too large: the field brakes the flow.
  {
    opp::DesignPoint p = opp::benchtopCandidate();
    p.density_kgpm3 = 1.0e-4;
    const opp::TargetReport r = opp::checkAgainstTargets(p);
    assert(!checkNamed(r, "Interaction parameter N").pass());
    assert(failCount(r) == 1);
  }
  // High Hall drift starves the load of current: J below the electrode
  // band's floor is a sign the point delivers almost nothing.
  {
    opp::DesignPoint p = opp::benchtopCandidate();
    p.hallParameter = 20.0;
    const opp::TargetReport r = opp::checkAgainstTargets(p);
    assert(!checkNamed(r, "Electrode current density (A/cm^2)").pass());
    assert(failCount(r) == 1);
  }
  // A viscous fluid drops Ha below the ">> 1" reading.
  {
    opp::DesignPoint p = opp::benchtopCandidate();
    p.dynamicViscosity_Pas = 1.0e2;
    const opp::TargetReport r = opp::checkAgainstTargets(p);
    assert(!checkNamed(r, "Hartmann number Ha").pass());
    assert(failCount(r) == 1);
  }
}

int main() {
  test_hartmann_number_matches_closed_form();
  test_interaction_parameter_matches_closed_form();
  test_effective_conductivity_hall_limits();
  test_lorentz_thrust_scales_with_current_and_field();
  test_solar_wind_power_is_trickle_scale();
  test_benchtop_candidate_meets_every_target();
  test_design_point_feeds_the_generator_unchanged();
  test_target_bounds_are_inclusive();
  test_each_geometry_range_catches_its_own_miss();
  test_non_dimensional_targets_catch_bad_physics();
  std::puts("All opp sizing-model tests passed.");
  return 0;
}
