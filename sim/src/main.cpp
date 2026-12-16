// Phase I sizing demo (see docs/testing-roadmap.md): explores one candidate
// benchtop-scale MHD generator design point and checks it against the
// non-dimensional targets from papers/2026-mhd-power-propulsion (Ha >> 1,
// N ~ 1-10, Rm << 1), plus the solar-wind trickle-charge estimate.
//
// These example numbers are ONE self-consistent point in the design space,
// not a claim that any benchtop core will be built to exactly these specs
// -- finding a good point is what this tool is for. Change the values in
// opp::benchtopCandidate() (opp/design_point.hpp) and re-run to explore the
// trade space.
#include <cstring>
#include <iomanip>
#include <iostream>

#include "opp/design_point.hpp"
#include "opp/lorentz_thruster.hpp"
#include "opp/mhd_generator.hpp"
#include "opp/solar_wind.hpp"

namespace {

// Machine-readable channel geometry for the CAD consistency test
// (cad/tests/test_cad_matches_design_point.py). Geometry only: the CAD model
// has no use for fluid properties.
void printDesignPointJson(const opp::DesignPoint& p) {
  std::cout << std::setprecision(17) << "{\n"
            << "  \"channelLength_m\": " << p.channelLength_m << ",\n"
            << "  \"channelHeight_m\": " << p.channelHeight_m << ",\n"
            << "  \"channelWidth_m\": " << p.channelWidth_m << ",\n"
            << "  \"magneticField_T\": " << p.magneticField_T << "\n"
            << "}\n";
}

}  // namespace

int main(int argc, char** argv) {
  // Edit opp::benchtopCandidate() in opp/design_point.hpp to explore a
  // different point; the CAD script is held to the same geometry by ctest.
  const opp::DesignPoint point = opp::benchtopCandidate();

  if (argc > 1 && std::strcmp(argv[1], "--design-point-json") == 0) {
    printDesignPointJson(point);
    return 0;
  }

  // --- MHD generator: one candidate benchtop design point ---
  const opp::MHDGeneratorConfig genCfg = point.generatorConfig();
  const double crossSectionArea_m2 = point.crossSectionArea_m2();
  const double hallParameter = point.hallParameter;

  opp::MHDGenerator generator(genCfg);

  std::cout << "=== MHD Generator (benchtop candidate point) ===\n";
  std::cout << "Hartmann number Ha:       " << generator.hartmannNumber()
            << "  (target: >> 1)\n";
  std::cout << "Interaction parameter N:  " << generator.interactionParameter()
            << "  (target: 1-10)\n";
  std::cout << "Magnetic Reynolds Rm:     " << generator.magneticReynoldsNumber()
            << "  (target: << 1)\n";
  std::cout << "Ideal Faraday EMF (V):    " << generator.idealFaradayVoltage_V() << "\n";
  std::cout << "Est. current density:    "
            << generator.estimatedCurrentDensity_Apm2(hallParameter) / 1.0e4
            << " A/cm^2  (electrode limit: 1-20 A/cm^2)\n";
  std::cout << "Est. power (upper bound): "
            << generator.estimatedPower_W(hallParameter, crossSectionArea_m2) / 1000.0
            << " kW  (total resistive dissipation, NOT a matched-load design number)\n\n";

  // --- The same point against every target the paper sets ---
  const opp::TargetReport report = opp::checkAgainstTargets(point);
  std::cout << "=== Design point vs. paper targets ===\n";
  for (const opp::TargetCheck& c : report.checks) {
    std::cout << (c.pass() ? "  PASS  " : "  FAIL  ") << std::left << std::setw(36) << c.name
              << std::right << c.value << "  (target: " << c.target << ")\n";
  }
  std::cout << (report.allPass() ? "All targets met.\n\n"
                                 : "One or more targets missed -- see FAIL lines above.\n\n");

  // --- Same channel, reconfigured as a Lorentz thruster ---
  opp::LorentzThrusterConfig thrCfg{};
  thrCfg.currentDensity_Apm2 = generator.estimatedCurrentDensity_Apm2(hallParameter);
  thrCfg.magneticField_T = genCfg.magneticField_T;
  thrCfg.crossSectionArea_m2 = crossSectionArea_m2;
  thrCfg.channelLength_m = genCfg.channelLength_m;

  opp::LorentzThruster thruster(thrCfg);
  std::cout << "=== Same channel, Lorentz thruster mode ===\n";
  std::cout << "Body force density:       " << thruster.bodyForceDensity_Npm3() << " N/m^3\n";
  std::cout << "Estimated thrust (upper bound): " << thruster.thrust_N() << " N\n\n";

  // --- Solar wind trickle-charge collector, 1 AU nominal ---
  opp::SolarWindConfig swCfg{};
  swCfg.numberDensity_per_m3 = 7.0e6;  // ~7 /cm^3, mid-range at 1 AU
  swCfg.velocity_mps = 400000.0;       // 400 km/s nominal
  swCfg.collectorArea_m2 = 100.0;      // a modest 100 m^2 collector
  swCfg.collectionEfficiency = 0.3;
  swCfg.particleMass_kg = opp::kProtonMass_kg;

  opp::SolarWindCollector collector(swCfg);
  std::cout << "=== Solar wind trickle-charge collector (1 AU, 100 m^2) ===\n";
  std::cout << "Dynamic pressure:         " << collector.dynamicPressure_Pa() * 1.0e9
            << " nPa  (expect ~1-3 nPa)\n";
  std::cout << "Available power:          " << collector.availablePower_W() * 1.0e6
            << " uW  (trickle-charge only -- not primary propulsion power)\n";

  return 0;
}
