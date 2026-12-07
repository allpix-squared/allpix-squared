/**
 * @file
 * @brief Implementation of charge sensitive amplifier digitization module
 *
 * @copyright Copyright (c) 2020-2025 CERN and the Allpix Squared authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

#include "CSADigitizerModule.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <mutex>
#include <numeric>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include <TFormula.h>
#include <TGraph.h>
#include <TH1.h>
#include <TH2.h>

#include "core/config/Configuration.hpp"
#include "core/geometry/Detector.hpp"
#include "core/log/log.h"
#include "core/messenger/Messenger.hpp"
#include "core/messenger/delegates.h"
#include "core/module/Event.hpp"
#include "core/module/Module.hpp"
#include "core/module/exceptions.h"
#include "core/utils/distributions.h"
#include "core/utils/text.h"
#include "core/utils/unit.h"
#include "objects/PixelCharge.hpp"
#include "objects/PixelHit.hpp"
#include "objects/PixelHitWithCharge.hpp"
#include "objects/PixelPulse.hpp"
#include "tools/ROOT.h"

using namespace allpix;

CSADigitizerModule::CSADigitizerModule(Configuration& config, Messenger* messenger, std::shared_ptr<Detector> detector)
    : DetectorModule(config, messenger, std::move(detector)) {

    // Require PixelCharge message for single detector
    messenger_->bindSingle<PixelChargeMessage>(this, MsgFlags::REQUIRED);

    // Read model
    model_ = config_.get<DigitizerType>("model");

    // Allow to use detector_capacitance as input_capacitance
    config_.setAlias("input_capacitance", "detector_capacitance", true);

    // Set defaults for config variables
    config_.setDefault<double>("integration_time", Units::get(500, "ns"));
    config_.setDefault<double>("threshold", Units::get(10e-3, "V"));
    config_.setDefault<bool>("ignore_polarity", false);

    config_.setDefault<double>("sigma_noise", Units::get(1e-4, "V"));

    config_.setDefault<bool>("output_pulsegraphs", false);
    config_.setDefault<bool>("output_plots", config_.get<bool>("output_pulsegraphs"));
    config_.setDefault<int>("output_plots_scale", Units::get(30, "ke"));
    config_.setDefault<int>("output_plots_bins", 100);
    config_.setDefault<bool>("sync_event_time", false);
    config_.setDefault<double>("tdc_offset", Units::get(0.0, "ns"));
    config_.setDefault<bool>("output_pixel_hit_with_charge", false);


    if(model_ == DigitizerType::SIMPLE) {
        // defaults for the "simple" parametrisation
        config_.setDefault<double>("feedback_capacitance", Units::get(5e-15, "C/V"));
        config_.setDefault<double>("rise_time_constant", Units::get(1e-9, "s"));
        config_.setDefault<double>("feedback_time_constant", Units::get(10e-9, "s")); // R_f * C_f
    } else if(model_ == DigitizerType::CSA) {
        // and for the "advanced" csa
        config_.setDefault<double>("feedback_capacitance", Units::get(5e-15, "C/V"));
        config_.setDefault<double>("krummenacher_current", Units::get(20e-9, "C/s"));
        config_.setDefault<double>("input_capacitance", Units::get(100e-15, "C/V"));
        config_.setDefault<double>("amp_output_capacitance", Units::get(20e-15, "C/V"));
        config_.setDefault<double>("transconductance", Units::get(50e-6, "C/s/V"));
        config_.setDefault<double>("weak_inversion_slope", 1.5);
        config_.setDefault<double>("temperature", 293.15);
    } else if(model_ == DigitizerType::GRAPH) {
        config_.setDefault<double>("graph_time_unit", Units::get(1, "s"));
        config_.setDefault<double>("graph_amplitude_unit", Units::get(1.0, "V/e"));
    }

    // Copy some variables from configuration to avoid lookups:
    integration_time_ = config_.get<double>("integration_time");

    // Time-of-Arrival
    if(config_.has("clock_bin_toa")) {
        store_toa_ = true;
        clock_toa_ = config_.get<double>("clock_bin_toa");
    }
    // Time-over-Threshold
    if(config_.has("clock_bin_tot")) {
        store_tot_ = true;
        clock_tot_ = config_.get<double>("clock_bin_tot");
    }

    // Synchronize the clock binning to global simulation time
    sync_event_time_ = config_.get<bool>("sync_event_time");
    tdc_offset_ = config_.get<double>("tdc_offset");

    sigma_noise_ = config_.get<double>("sigma_noise");
    threshold_ = config_.get<double>("threshold");
    ignore_polarity_ = config.get<bool>("ignore_polarity");

    if(model_ == DigitizerType::SIMPLE) {
        auto tauF = config_.get<double>("feedback_time_constant");
        auto tauR = config_.get<double>("rise_time_constant");
        auto capacitance_feedback = config_.get<double>("feedback_capacitance");
        auto resistance_feedback = tauF / capacitance_feedback;

        calculate_impulse_response_ =
            std::make_unique<TFormula>("response_function", "[0]*(TMath::Exp(-x/[1])-TMath::Exp(-x/[2]))/([1]-[2])");
        calculate_impulse_response_->SetParameters(resistance_feedback, tauF, tauR);

        LOG(DEBUG) << "Parameters: cf = " << Units::display(capacitance_feedback, {"C/V", "fC/mV"})
                   << ", rf = " << Units::display(resistance_feedback, "V*s/C")
                   << ", tauF = " << Units::display(tauF, {"ns", "us", "ms", "s"})
                   << ", tauR = " << Units::display(tauR, {"ns", "us", "ms", "s"});
    } else if(model_ == DigitizerType::CSA) {
        auto ikrum = config_.get<double>("krummenacher_current");
        if(ikrum <= 0) {
            throw InvalidValueError(
                config_, "krummenacher_current", "The Krummenacher feedback current has to be positive definite.");
        }

        auto capacitance_input =
            config_.get<double>("input_capacitance"); // C_input = C_detector + C_feedback + C_parasitics
        auto capacitance_feedback = config_.get<double>("feedback_capacitance");
        auto capacitance_output = config_.get<double>("amp_output_capacitance");
        auto gm = config_.get<double>("transconductance");
        auto n_wi = config_.get<double>("weak_inversion_slope");
        auto boltzmann_kT = Units::get(8.6173333e-5, "eV/K") * config_.get<double>("temperature");

        // helper variables: transconductance and resistance in the feedback loop
        // weak inversion: gf = I/(n V_t) (e.g. Binkley "Tradeoff and Optimisation in Analog CMOS design")
        // n is the weak inversion slope factor (degradation of exponential MOS drain current compared to bipolar transistor
        // collector current) and it is process specific
        // n_wi typically 1.5, for circuit described in  Kleczek 2016 JINST11 C12001: I->I_krumm/2
        auto transconductance_feedback = ikrum / (2.0 * n_wi * boltzmann_kT);
        auto resistance_feedback = 2. / transconductance_feedback; // feedback resistor
        auto tauF = resistance_feedback * capacitance_feedback;
        auto tauR = (capacitance_input * capacitance_output) / (gm * capacitance_feedback);

        calculate_impulse_response_ =
            std::make_unique<TFormula>("response_function", "[0]*(TMath::Exp(-x/[1])-TMath::Exp(-x/[2]))/([1]-[2])");
        calculate_impulse_response_->SetParameters(resistance_feedback, tauF, tauR);

        LOG(DEBUG) << "Parameters: rf = " << Units::display(resistance_feedback, "V*s/C")
                   << ", capacitance_feedback = " << Units::display(capacitance_feedback, {"C/V", "fC/mV"})
                   << ", capacitance_input = " << Units::display(capacitance_input, {"C/V", "fC/mV"})
                   << ", capacitance_output = " << Units::display(capacitance_output, {"C/V", "fC/mV"})
                   << ", gm = " << Units::display(gm, "C/s/V")
                   << ", tauF = " << Units::display(tauF, {"ns", "us", "ms", "s"})
                   << ", tauR = " << Units::display(tauR, {"ns", "us", "ms", "s"}) << ", weak_inversion_slope = " << n_wi
                   << ", temperature = " << Units::display(config_.get<double>("temperature"), "K");
    } else if(model_ == DigitizerType::CUSTOM) {
        calculate_impulse_response_ =
            std::make_unique<TFormula>("response_function", (config_.get<std::string>("response_function")).c_str());

        if(!calculate_impulse_response_->IsValid()) {
            throw InvalidValueError(
                config_, "response_function", "The response function is not a valid ROOT::TFormula expression.");
        }

        if(calculate_impulse_response_->GetNdim() != 1) {
            throw InvalidValueError(config_,
                                    "response_function",
                                    "The response function has " +
                                        allpix::to_string(calculate_impulse_response_->GetNdim()) +
                                        " dimensions, only one expected.");
        }

        auto parameters = config_.getArray<double>("response_parameters");

        // check if number of parameters match up
        if(static_cast<size_t>(calculate_impulse_response_->GetNpar()) != parameters.size()) {
            throw InvalidValueError(
                config_,
                "response_parameters",
                "The number of function parameters does not line up with the amount of parameters in the function.");
        }

        for(size_t n = 0; n < parameters.size(); ++n) {
            calculate_impulse_response_->SetParameter(static_cast<int>(n), parameters[n]);
        }

        LOG(DEBUG) << "Response function successfully initialized with " << parameters.size() << " parameters";
    } else if(model_ == DigitizerType::GRAPH) {
        const auto graph_path = config_.getPath("graph_file", true);
        graph_impulse_response_ = std::make_unique<TGraph>(graph_path.c_str(), "%lg,%lg");
        graph_time_unit_ = config_.get<double>("graph_time_unit");
        graph_amplitude_unit_ = config_.get<double>("graph_amplitude_unit");
    }

    output_plots_ = config_.get<bool>("output_plots");
    output_pulsegraphs_ = config_.get<bool>("output_pulsegraphs");
    output_pixel_hit_with_charge_ = config_.get<bool>("output_pixel_hit_with_charge");

    // Enable multithreading of this module if multithreading is enabled and no per-event output plots are requested:
    // FIXME: Review if this is really the case or we can still use multithreading
    if(!output_pulsegraphs_) {
        allow_multithreading();
    } else {
        LOG(WARNING) << "Per-event pulse graphs requested, disabling parallel event processing";
    }
}

void CSADigitizerModule::initialize() {

    // Check for sensible configuration of threshold:
    if(ignore_polarity_ && threshold_ < 0) {
        LOG(WARNING)
            << "Negative threshold configured but signal polarity is ignored, this might lead to unexpected results.";
    }

    if(output_plots_) {
        LOG(TRACE) << "Creating output plots";

        // Plot axis are in kilo electrons - convert from framework units!
        const int maximum = static_cast<int>(Units::convert(config_.get<int>("output_plots_scale"), "ke"));
        auto nbins = config_.get<int>("output_plots_bins");

        // Create histograms if needed
        h_tot_ = CreateHistogram<TH1D>(
            "signal",
            (store_tot_ ? "Time-over-Threshold;time over threshold [clk];pixels" : "Signal;signal;pixels"),
            (store_tot_ ? static_cast<int>(integration_time_ / clock_tot_) : nbins),
            0,
            (store_tot_ ? integration_time_ / clock_tot_ : 1000));
        h_toa_ = CreateHistogram<TH1D>(
            "time",
            (store_toa_ ? "Time-of-Arrival;time of arrival [clk];pixels" : "Time-of-Arrival;time of arrival [ns];pixels"),
            (store_toa_ ? static_cast<int>(integration_time_ / clock_toa_) : nbins),
            0,
            (store_toa_ ? integration_time_ / clock_toa_ : integration_time_));
        h_pxq_vs_tot_ = CreateHistogram<TH2D>("pxqvstot",
                                              "ToT vs raw pixel charge;pixel charge [ke];ToT [ns]",
                                              nbins,
                                              0,
                                              maximum,
                                              nbins,
                                              0,
                                              integration_time_);
    }
}

void CSADigitizerModule::run(Event* event) {
    auto pixel_message = messenger_->fetchMessage<PixelChargeMessage>(this, event);

    // Loop through all pixels with charges
    //std::vector<PixelHit> hits;
    using HitCollection = std::variant< std::vector<PixelHit>, std::vector<PixelHitWithCharge> >;
    HitCollection hits;
    if(output_pixel_hit_with_charge_) {
        hits = std::vector<PixelHitWithCharge>{};
    } else {
        hits = std::vector<PixelHit>{};
    }

    /*if(output_pixel_hit_with_charge_) {
        auto& pixel_hits =
            std::get<std::vector<PixelHitWithCharge>>(hits);
    } else {
        auto& pixel_hits_with_charge =
            std::get<std::vector<PixelHit>>(hits);
    }*/

    std::vector<PixelPulse> pulses;
    for(const auto& pixel_charge : pixel_message->getData()) {
        auto pixel = pixel_charge.getPixel();
        auto pixel_index = pixel.getIndex();
        auto inputcharge = static_cast<double>(pixel_charge.getCharge());

        LOG(DEBUG) << "Received pixel " << pixel_index << ", charge " << Units::display(inputcharge, "e");

        const auto& pulse = pixel_charge.getPulse(); // the pulse containing charges and times

        if(!pulse.isInitialized()) {
            throw ModuleError("No pulse information available.");
        }

        auto timestep = pulse.getBinning();
        LOG(DEBUG) << "Timestep: " << timestep << " integration_time: " << integration_time_;
        auto ntimepoints = static_cast<size_t>(std::lround(integration_time_ / timestep));

        std::call_once(first_event_flag_, [&]() {
            // initialize impulse response function - assume all time bins are equal
            impulse_response_function_.reserve(ntimepoints);
            for(size_t itimepoint = 0; itimepoint < ntimepoints; ++itimepoint) {
                if(model_ != DigitizerType::GRAPH) {
                    impulse_response_function_.push_back(
                        calculate_impulse_response_->Eval(timestep * static_cast<double>(itimepoint)));
                } else {
                    LOG(TRACE) << timestep * static_cast<double>(itimepoint) << ", "
                               << graph_impulse_response_->Eval(timestep * static_cast<double>(itimepoint) /
                                                                graph_time_unit_);
                    impulse_response_function_.push_back(
                        graph_impulse_response_->Eval(timestep * static_cast<double>(itimepoint) / graph_time_unit_) *
                        graph_amplitude_unit_);
                }
            }

            if(output_plots_) {
                // Generate x-axis:
                std::vector<double> time(impulse_response_function_.size());
                // clang-format off
                std::ranges::generate(time, [n = 0.0, timestep]() mutable noexcept {  auto now = n; n += timestep; return now; });
                // clang-format on

                TGraph response_graph(
                    static_cast<int>(impulse_response_function_.size()), time.data(), impulse_response_function_.data());
                response_graph.GetXaxis()->SetTitle("t [ns]");
                response_graph.GetYaxis()->SetTitle("amp. response");
                response_graph.SetTitle("Amplifier response function");
                getROOTDirectory()->WriteTObject(&response_graph, "response_function");
                getROOTDirectory()->WriteTObject(graph_impulse_response_.get(), "graph_impulse_response");
            }

            LOG(INFO) << "Initialized impulse response with timestep " << Units::display(timestep, {"ps", "ns", "us"})
                      << " and integration time " << Units::display(integration_time_, {"ns", "us", "ms"})
                      << ", samples: " << ntimepoints;
        });

        Pulse amplified_pulse(timestep, integration_time_);
        LOG(TRACE) << "Preparing pulse for pixel " << pixel_index << ", " << pulse.size() << " bins of "
                   << Units::display(timestep, {"ps", "ns"}) << ", total charge: " << Units::display(pulse.getCharge(), "e");

        // Convolution of the input pulse with the impulse response (size ntimepoints)
        for(size_t k = 0; k < ntimepoints; ++k) {
            double outsum{};
            // Convolution: multiply pulse.at(k - i) * impulse_response_function_.at(i), when (k - i) < input length
            // -> no point to start i at 0, start from jmin:
            const size_t jmin = (k >= pulse.size() - 1) ? k - (pulse.size() - 1) : 0;
            for(size_t i = jmin; i <= k; ++i) {
                outsum += pulse.at(k - i) * impulse_response_function_.at(i);
            }
            amplified_pulse.addCharge(outsum, timestep * static_cast<double>(k));
        }

        if(output_pulsegraphs_) {
            // Fill a graph with the pulse:
            create_output_pulsegraphs(std::to_string(event->number),
                                      std::to_string(pixel_index.x()) + "-" + std::to_string(pixel_index.y()),
                                      "amp_pulse",
                                      "Amplifier signal without noise",
                                      timestep,
                                      amplified_pulse);
        }

        // Apply noise to the amplified pulse
        allpix::normal_distribution<double> pulse_smearing(0, sigma_noise_);
        LOG(TRACE) << "Adding electronics noise with sigma = " << Units::display(sigma_noise_, {"mV", "V"});
        std::ranges::transform(amplified_pulse, amplified_pulse.begin(), [&pulse_smearing, &event](auto& c) {
            return c + (pulse_smearing(event->getRandomEngine()));
        });

        // Fill a graphs with the individual pixel pulses:
        if(output_pulsegraphs_) {
            create_output_pulsegraphs(std::to_string(event->number),
                                      std::to_string(pixel_index.x()) + "-" + std::to_string(pixel_index.y()),
                                      "amp_pulse_noise",
                                      "Amplifier signal with added noise",
                                      timestep,
                                      amplified_pulse);
        }

        // Store amplified pulse for dispatch
        pulses.emplace_back(pixel, amplified_pulse, &pixel_charge);

        double time_offset = tdc_offset_;
        if(sync_event_time_) {
            time_offset += pixel_charge.getGlobalTime();
        }

        // Find threshold crossing - if any:
        auto arrival = get_toa(timestep, amplified_pulse, time_offset);
        if(!std::get<0>(arrival)) {
            LOG(DEBUG) << "Amplified signal never crossed threshold, continuing.";
            continue;
        }

        // Decide whether to store ToA or arrival time:
        auto time = (store_toa_ ? static_cast<double>(std::get<1>(arrival)) : std::get<2>(arrival));

        // Decide whether to store ToT or the pulse integral:
        auto charge = (store_tot_ ? static_cast<double>(get_tot(timestep, std::get<2>(arrival), amplified_pulse))
                                  : std::accumulate(amplified_pulse.begin(), amplified_pulse.end(), 0.0));

        LOG(DEBUG) << "Pixel " << pixel_index << ": time "
                   << (store_toa_ ? std::to_string(static_cast<int>(time)) + "clk"
                                  : Units::display(time, {"ps", "ns", "us"}))
                   << ", signal "
                   << (store_tot_ ? std::to_string(static_cast<int>(charge)) + "clk"
                                  : Units::display(charge, {"V*s", "mV*s"}));

        // Fill histograms if requested
        if(output_plots_) {
            h_tot_->Fill(charge);
            h_toa_->Fill(time);
            h_pxq_vs_tot_->Fill(inputcharge / 1e3, charge);
        }

        // Add the hit to the hitmap
        if(output_pixel_hit_with_charge_) {
             std::get<std::vector<PixelHitWithCharge>>(hits).emplace_back(
                pixel, time, pixel_charge.getGlobalTime() + std::get<2>(arrival), charge, inputcharge, &pixel_charge);
            }
        else{
             std::get<std::vector<PixelHit>>(hits).emplace_back(
                pixel, time, pixel_charge.getGlobalTime() + std::get<2>(arrival), charge, &pixel_charge, &pulses.back());
            }
    }

    // Output summary and update statistics
        if(output_pixel_hit_with_charge_){
        LOG(INFO) << "Digitized " <<  std::get<std::vector<PixelHitWithCharge>>(hits).size() << " pixel hits";
        } else {
        LOG(INFO) << "Digitized " <<  std::get<std::vector<PixelHit>>(hits).size() << " pixel hits";
        }

    if(!pulses.empty()) {
        // Create and dispatch hit message
        auto pulses_message = std::make_shared<PixelPulseMessage>(std::move(pulses), getDetector());
        messenger_->dispatchMessage(this, pulses_message, event);
    }

    if(output_pixel_hit_with_charge_ &&!std::get<std::vector<PixelHitWithCharge>>(hits).empty()){
        // Create and dispatch hit message
        auto hits_message = std::make_shared<PixelHitWithChargeMessage>(std::move( std::get<std::vector<PixelHitWithCharge>>(hits)), getDetector());
        messenger_->dispatchMessage(this, hits_message, event);
    }else if(!output_pixel_hit_with_charge_ &&!std::get<std::vector<PixelHit>>(hits).empty()){
        // Create and dispatch hit message
        auto hits_message = std::make_shared<PixelHitMessage>(std::move( std::get<std::vector<PixelHit>>(hits)), getDetector());
        messenger_->dispatchMessage(this, hits_message, event);
    }
}

std::tuple<bool, unsigned int, double>
CSADigitizerModule::get_toa(double timestep, const std::vector<double>& pulse, double time_offset) const {

    LOG(TRACE) << "Calculating time-of-arrival";
    bool threshold_crossed = false;
    auto comparator_cycles = static_cast<unsigned int>(std::floor(time_offset / clock_toa_));
    double arrival_time = time_offset;

    // Lambda for threshold calculation:
    auto is_above_threshold = [this](double bin) {
        if(ignore_polarity_) {
            return (std::fabs(bin) > std::fabs(threshold_));
        }
        return (threshold_ > 0 ? bin > threshold_ : bin < threshold_);
    };

    // Find the point where the signal crosses the threshold, latch ToA
    while(arrival_time < integration_time_ + time_offset) {
        auto bin = pulse.at(static_cast<size_t>(std::floor((arrival_time - time_offset) / timestep)));
        if(is_above_threshold(bin)) {
            threshold_crossed = true;
            break;
        };
        comparator_cycles++;
        arrival_time += (store_toa_ ? clock_toa_ : timestep);
    }
    return {threshold_crossed, comparator_cycles, arrival_time};
}

unsigned int CSADigitizerModule::get_tot(double timestep, double arrival_time, const std::vector<double>& pulse) const {

    LOG(TRACE) << "Calculating time-over-threshold, starting at " << Units::display(arrival_time, {"ps", "ns", "us"});
    unsigned int tot_clock_cycles = 0;

    // Lambda for threshold calculation:
    auto is_below_threshold = [this](double bin) {
        if(ignore_polarity_) {
            return (std::fabs(bin) < std::fabs(threshold_));
        }
        return (threshold_ > 0 ? bin < threshold_ : bin > threshold_);
    };

    // Start calculation from the next ToT clock cycle following the threshold crossing
    auto tot_time = clock_tot_ * std::ceil(arrival_time / clock_tot_);
    while(tot_time < integration_time_) {
        auto bin = pulse.at(static_cast<size_t>(std::floor(tot_time / timestep)));
        if(is_below_threshold(bin)) {
            break;
        }
        tot_clock_cycles++;
        tot_time += clock_tot_;
    }
    return tot_clock_cycles;
}

void CSADigitizerModule::create_output_pulsegraphs(const std::string& s_event_num,
                                                   const std::string& s_pixel_index,
                                                   const std::string& s_name,
                                                   const std::string& s_title,
                                                   double timestep,
                                                   const std::vector<double>& plot_pulse_vec) {

    // Generate x-axis:
    std::vector<double> amptime(plot_pulse_vec.size());
    // clang-format off
    std::ranges::generate(amptime, [n = 0.0, timestep]() mutable noexcept {  auto now = n; n += timestep; return now; });
    // clang-format on

    // scale the y-axis values to be in mV instead of MV
    std::vector<double> pulse_in_mV(plot_pulse_vec.size());
    std::ranges::transform(plot_pulse_vec, pulse_in_mV.begin(), [](auto& c) { return Units::convert(c, "mV"); });

    const std::string name = s_name + "_ev" + s_event_num + "_px" + s_pixel_index;
    TGraph csa_pulse_graph(static_cast<int>(pulse_in_mV.size()), amptime.data(), pulse_in_mV.data());
    csa_pulse_graph.GetXaxis()->SetTitle("t [ns]");
    csa_pulse_graph.GetYaxis()->SetTitle("CSA output [mV]");
    csa_pulse_graph.SetTitle((s_title + " in pixel (" + s_pixel_index + ")").c_str());
    getROOTDirectory()->WriteTObject(&csa_pulse_graph, name.c_str());
}
