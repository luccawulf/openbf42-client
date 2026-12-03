// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace bf::ce {
// The game updates these values once per controller callback. Speed inputs
// come from the CE body's velocity in CE units per simulation tick.
class TruckControls {
public:
    float drive = 0;
    float steering = 0;
    float steeringScale = .075f;
    float fuel = 1;
    std::size_t gear = 0;

    float gearRatio() const {return ratios[gear];}

    struct Input {
        float turn;
        float throttle;
        float speed;
        float forwardSpeed;
        float damageFraction;
        bool disabled;           // controller flags +0x46 bit 4
        bool acceptsInput;       // controller flags +0x2b4 bit 3
        bool ignoreEmptyFuel;    // world override or controller +0x46 bit 6
    };

    void update(const Input& input,float steeringNumerator=.05f,bool independentSteering=false) {
        // Damage processing precedes this routine's early return in CE.
        if (input.disabled) return;
        const bool powered=input.acceptsInput && input.damageFraction < .8 &&
            (fuel > .0001 || input.ignoreEmptyFuel);
        // The armoured car writes steering before testing its engine, fuel and health.
        if (independentSteering || powered) {
            steering = input.turn;
            steeringScale = input.speed > 0
                ? static_cast<float>(std::min(.02, double(steeringNumerator) / (input.speed * std::sqrt(double(input.speed)))))
                : .02f;
        } else {
            steering = 0;
        }
        if (powered) {
            if (input.throttle > 0 || (input.throttle < 0 && input.forwardSpeed <= 0)) {
                drive = static_cast<float>(drive + input.throttle * driveStep);
            } else if (input.throttle == 0 && input.forwardSpeed >= 0) {
                drive = std::max(0.f, static_cast<float>(drive - coastStep));
            } else if (input.throttle == 0) {
                drive = std::min(0.f, static_cast<float>(drive + driveStep));
            } else {
                drive = 0;
            }
            drive = std::clamp(drive, -1.f, 1.f);
        } else {
            drive = 0;
        }

        // 0x44e8d0 debits the pre-shift drive demand even with the override.
        fuel = static_cast<float>(double(fuel) - double(std::abs(drive)) * .0001f);
        if (fuel <= .0001 && !input.ignoreEmptyFuel) {
            fuel = drive = 0;
        }
        // The body sound dispatcher is called here, before the two shifts.
        if (drive > .95 && gear < 3) changeGear(gear + 1);
        if (drive < .45 && gear > 0) changeGear(gear - 1);
    }

private:
    // Rdata doubles at 0x4a13f0 / 0x4a1388.
    static constexpr double driveStep = 0.06868131868131869;
    static constexpr double coastStep = 0.0027472527472527475;
    static constexpr float second = 1.7f, third = static_cast<float>(second * 1.5);
    static constexpr std::array<float,4> ratios{1.f, second, third, static_cast<float>(third * 1.4)};
    void changeGear(std::size_t next) {
        drive = static_cast<float>((double(ratios[gear]) / ratios[next]) * drive);
        gear = next;
    }
};
}
