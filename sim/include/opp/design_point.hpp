#pragma once
#include <cstddef>
#include <limits>

#include "opp/mhd_generator.hpp"

namespace opp {

// One complete candidate design point for the MHD channel: geometry plus the
// working-fluid properties the sizing models need. This is the single place
// the benchtop numbers live. `opp_sim_demo` prints from it, the tests check
// it, and `cad/mhd_core_blender.py` is held to the same geometry by a ctest
// (see cad/tests/), so the CAD model cannot quietly drift away from the
// point the simulation is exploring.
//
// Axis convention, shared with the CAD script:
//   z -- flow direction, along the channel length L
//   y -- electrode gap h (the Faraday / v x B direction)
//   x -- channel width w, which is also the applied magnetic field direction
// With v along z and B along x, v x B points along y, across the electrode
// gap -- which is why the field has to be transverse to the flow. A field
// along the flow axis (from coils wound around the duct) induces no EMF.
struct DesignPoint {
  double magneticField_T;       // B
  double channelLength_m;       // L
  double channelHeight_m;       // h, electrode gap
  double channelWidth_m;        // w, across the field
  double conductivity_Spm;      // sigma
  double density_kgpm3;         // rho
  double velocity_mps;          // v
  double dynamicViscosity_Pas;  // mu
  double hallParameter;         // beta

  double crossSectionArea_m2() const { return channelHeight_m * channelWidth_m; }

  MHDGeneratorConfig generatorConfig() const {
    MHDGeneratorConfig cfg{};
    cfg.magneticField_T = magneticField_T;
    cfg.channelLength_m = channelLength_m;
    cfg.channelHeight_m = channelHeight_m;
    cfg.conductivity_Spm = conductivity_Spm;
    cfg.density_kgpm3 = density_kgpm3;
    cfg.velocity_mps = velocity_mps;
    cfg.dynamicViscosity_Pas = dynamicViscosity_Pas;
    return cfg;
  }
};

// The benchtop candidate point explored in Phase I (docs/testing-roadmap.md).
// One self-consistent point in the design space, using literature-range
// placeholder fluid properties until Phase II benchtop measurements exist --
// not a claim that a core will be built to exactly these numbers.
inline DesignPoint benchtopCandidate() {
  DesignPoint p{};
  p.magneticField_T = 1.5;          // within the 0.5-3 T target range
  p.channelLength_m = 0.4;          // within the 20-80 cm target range
  p.channelHeight_m = 0.03;         // within the 1-5 cm target range
  p.channelWidth_m = 0.1;           // within the 5-15 cm target range
  p.conductivity_Spm = 100.0;       // within the 100-1000 S/m target range
  p.density_kgpm3 = 0.01;           // low-pressure seeded vapor, not free-stream plasma
  p.velocity_mps = 1000.0;
  p.dynamicViscosity_Pas = 1.0e-5;  // typical low-density gas
  p.hallParameter = 0.5;            // moderate Hall drift, needs segmented electrodes
  return p;
}

// One target from papers/2026-mhd-power-propulsion that a design point is
// held to. `min`/`max` are inclusive; an open side is +/- infinity.
struct TargetCheck {
  const char* name;
  const char* target;  // the target as the paper states it, for printing
  double value;
  double min;
  double max;

  bool pass() const { return value >= min && value <= max; }
};

constexpr std::size_t kTargetCheckCount = 9;

struct TargetReport {
  TargetCheck checks[kTargetCheckCount];

  bool allPass() const {
    for (const TargetCheck& c : checks) {
      if (!c.pass()) return false;
    }
    return true;
  }
};

// The paper states "Ha >> 1" and "Rm << 1" without a number. These are the
// thresholds this tool reads them as: an order of magnitude either way.
constexpr double kHartmannMin = 10.0;
constexpr double kMagneticReynoldsMax = 0.1;

// Checks a design point against the geometry ranges and non-dimensional
// targets the paper sets for a benchtop core. Passing means the point is
// worth taking to the next step, not that a channel built to it will work:
// every model behind these numbers is first-order (docs/physics-basis.md).
inline TargetReport checkAgainstTargets(const DesignPoint& p) {
  const MHDGenerator gen(p.generatorConfig());
  const double inf = std::numeric_limits<double>::infinity();
  const double currentDensity_Apcm2 = gen.estimatedCurrentDensity_Apm2(p.hallParameter) / 1.0e4;

  TargetReport r = {{
      {"Magnetic field B (T)", "0.5-3", p.magneticField_T, 0.5, 3.0},
      {"Channel length L (m)", "0.2-0.8", p.channelLength_m, 0.2, 0.8},
      {"Electrode gap h (m)", "0.01-0.05", p.channelHeight_m, 0.01, 0.05},
      {"Channel width w (m)", "0.05-0.15", p.channelWidth_m, 0.05, 0.15},
      {"Conductivity sigma (S/m)", "100-1000", p.conductivity_Spm, 100.0, 1000.0},
      {"Hartmann number Ha", ">> 1 (read as >= 10)", gen.hartmannNumber(), kHartmannMin, inf},
      {"Interaction parameter N", "1-10", gen.interactionParameter(), 1.0, 10.0},
      {"Magnetic Reynolds Rm", "<< 1 (read as <= 0.1)", gen.magneticReynoldsNumber(), -inf,
       kMagneticReynoldsMax},
      {"Electrode current density (A/cm^2)", "1-20", currentDensity_Apcm2, 1.0, 20.0},
  }};
  return r;
}

}  // namespace opp
