// SPDX-License-Identifier: GPL-3.0-or-later
// A match recorded under weather (0.24.0): its header keeps the weather and the sea, and one without any is
// written as before.
#pragma once
#include "match_demo.hpp"

template<class Run,class Check>void matchDemoWeatherTests(Run&& run,Check&& check){
    const auto path=std::filesystem::temp_directory_path()/"openbf42_weather.obf42demo";
    run("a recorded match keeps its weather and sea",[&]{
        bf::demo::Header h;h.mod="bf1942";h.map="Wake";h.settings.team=2;h.settings.cooperative=true;h.seed=77;
        h.weather=bf::demo::WeatherStart{2,true,4000000000u,123.456789,.25f,.5f,true,.75f,.3f,912.5f};
        {bf::demo::Writer w(path,h);}
        bf::demo::Reader r(path);check(r.version==5&&r.header.weather.has_value());const auto& w=*r.header.weather;
        check(w.weather==2&&w.changing&&w.seed==4000000000u&&w.seconds==123.456789&&w.wet==.25f&&w.snow==.5f);
        check(w.sea&&w.rise==.75f&&w.swell==.3f&&w.clock==912.5f);check(r.header.settings.cooperative&&r.header.seed==77&&r.header.map=="Wake");
    });
    run("a recorded match without weather is as before",[&]{
        bf::demo::Header h;h.mod="bf1942";h.map="Wake";h.settings.team=2;
        {bf::demo::Writer w(path,h);}
        {bf::demo::Reader r(path);check(r.version==2&&!r.header.weather);}
        h.settings.cooperative=true;{bf::demo::Writer w(path,h);}
        {bf::demo::Reader r(path);check(r.version==4&&!r.header.weather&&r.header.settings.cooperative);}
        std::filesystem::remove(path);
    });
    run("a recording with impossible weather is refused",[&]{
        bf::demo::Header h;h.mod="bf1942";h.map="Wake";h.settings.team=2;h.weather=bf::demo::WeatherStart{};h.weather->rise=500;
        {bf::demo::Writer w(path,h);}
        bool refused=false;try{bf::demo::Reader r(path);}catch(const std::exception&){refused=true;}
        std::filesystem::remove(path);check(refused);
    });
}
