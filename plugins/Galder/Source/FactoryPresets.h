#pragma once

#include <sbaudio_common/sbaudio_common.h>
#include "Params.h"

// Factory presets. Parameters that are not listed get their default value (see Params.h).
namespace galder
{
    inline std::vector<sbaudio::FactoryPreset> factoryPresets()
    {
        using V = std::vector<std::pair<juce::String, float>>;
        auto P = [] (const char* name, V v) { return sbaudio::FactoryPreset { u8s (name), std::move (v) }; };

        // building blocks
        const V clean { { "eq_on", 1 }, { "eq1_on", 1 }, { "eq1_freq", 85 }, { "st_on", 1 }, { "st_amount", 35 },
                        { "sc_on", 1 }, { "sc_amount", 50 }, { "ds_on", 1 }, { "ds_amount", 50 }, { "lm_on", 1 } };
        auto with = [] (V base, V extra) { for (auto& e : extra) base.push_back (e); return base; };

        return {
            P ("Start: Ren vokal", clean),

            P ("Pop: Moderne lead", with (clean, {
                { "st_amount", 45 }, { "eq3_on", 1 }, { "eq3_freq", 300 }, { "eq3_gain", -2.5f }, { "eq6_on", 1 }, { "eq6_freq", 3200 }, { "eq6_gain", 2.5f },
                { "eq7_on", 1 }, { "eq7_gain", 3.5f }, { "c1_on", 1 }, { "c1_mode", 1 }, { "c1_thresh", -18 }, { "c1_ratio", 2.5f },
                { "sc_amount", 60 }, { "sc_balance", 20 }, { "ds_amount", 60 }, { "sa_on", 1 }, { "sa_mode", 0 }, { "sa_drive", 4 }, { "sa_air", 14 },
                { "dm_on", 1 }, { "dm_amount", 15 }, { "dl_on", 1 }, { "dl_note", 8 }, { "dl_mix", 8 }, { "dl_fb", 25 },
                { "rv_on", 1 }, { "rv_algo", aura::Plate }, { "rv_decay", 1.6f }, { "rv_predelay", 40 }, { "rv_mix", 14 } })),

            P ("Pop: Luftig og nær", with (clean, {
                { "eq2_on", 1 }, { "eq2_freq", 150 }, { "eq2_gain", 1.5f }, { "eq7_on", 1 }, { "eq7_freq", 11000 }, { "eq7_gain", 5 },
                { "c2_on", 1 }, { "c2_thresh", -20 }, { "sc_amount", 55 }, { "sc_balance", -20 }, { "ds_amount", 65 }, { "sa_on", 1 }, { "sa_mode", 1 }, { "sa_drive", 3 },
                { "sa_air", 25 }, { "rv_on", 1 }, { "rv_algo", aura::Chamber }, { "rv_decay", 1.2f }, { "rv_mix", 10 } })),

            P ("Rock: Kraftig lead", with (clean, {
                { "eq1_freq", 100 }, { "eq4_on", 1 }, { "eq4_freq", 700 }, { "eq4_gain", -2 }, { "eq6_on", 1 }, { "eq6_freq", 2800 }, { "eq6_gain", 3 },
                { "c1_on", 1 }, { "c1_mode", 3 }, { "c1_thresh", -19 }, { "c1_ratio", 3 }, { "c1_attack", 3 }, { "c1_release", 80 },
                { "sc_amount", 70 }, { "sc_balance", 50 }, { "sa_on", 1 }, { "sa_mode", 3 }, { "sa_drive", 8 },
                { "dm_on", 1 }, { "dm_amount", 12 }, { "dl_on", 1 }, { "dl_mode", 1 }, { "dl_note", 6 }, { "dl_mix", 9 },
                { "rv_on", 1 }, { "rv_algo", aura::Room }, { "rv_decay", 1.0f }, { "rv_mix", 10 } })),

            P ("Rock: Skitten og rå", with (clean, {
                { "eq1_freq", 150 }, { "eq8_on", 1 }, { "eq8_freq", 9000 }, { "eq6_on", 1 }, { "eq6_freq", 1800 }, { "eq6_gain", 4 },
                { "c1_on", 1 }, { "c1_mode", 3 }, { "c1_thresh", -20 }, { "c1_ratio", 4 }, { "c1_attack", 1 },
                { "sa_on", 1 }, { "sa_mode", 4 }, { "sa_drive", 14 }, { "sa_mix", 70 }, { "dl_on", 1 }, { "dl_mode", 2 }, { "dl_note", 5 },
                { "dl_mix", 12 }, { "dl_fb", 35 } })),

            P ("Rap: Fremme i miksen", with (clean, {
                { "eq1_freq", 100 }, { "eq3_on", 1 }, { "eq3_freq", 280 }, { "eq3_gain", -3 }, { "eq6_on", 1 }, { "eq6_freq", 4000 }, { "eq6_gain", 3 },
                { "c1_on", 1 }, { "c1_mode", 3 }, { "c1_thresh", -19 }, { "c1_ratio", 3 }, { "sc_amount", 70 }, { "sc_balance", 60 },
                { "ds_amount", 70 }, { "sa_on", 1 }, { "sa_mode", 2 }, { "sa_drive", 6 }, { "sa_air", 11 },
                { "rv_on", 1 }, { "rv_algo", aura::Room }, { "rv_decay", 0.7f }, { "rv_mix", 6 } })),

            P ("Rap: Dobling og adlibs", with (clean, {
                { "eq1_freq", 120 }, { "c1_on", 1 }, { "c1_mode", 3 }, { "c1_thresh", -18 }, { "c1_ratio", 2.5f }, { "sc_amount", 60 }, { "sa_on", 1 }, { "sa_mode", 3 }, { "sa_drive", 5 },
                { "dm_on", 1 }, { "dm_mode", 0 }, { "dm_amount", 45 }, { "dm_width", 100 }, { "dl_on", 1 }, { "dl_note", 5 },
                { "dl_throwonly", 1 }, { "dl_mix", 35 } })),

            P ("R&B: Silke", with (clean, {
                { "eq2_on", 1 }, { "eq2_freq", 140 }, { "eq2_gain", 2 }, { "eq7_on", 1 }, { "eq7_gain", 4 }, { "c1_on", 1 }, { "c1_mode", 2 },
                { "c1_thresh", -19 }, { "c1_ratio", 2.5f }, { "sc_amount", 50 }, { "sc_balance", -10 }, { "ds_amount", 60 }, { "sa_on", 1 }, { "sa_mode", 1 },
                { "sa_drive", 3 }, { "sa_air", 16 }, { "dm_on", 1 }, { "dm_mode", 1 }, { "dm_amount", 10 },
                { "dl_on", 1 }, { "dl_mode", 1 }, { "dl_note", 9 }, { "dl_mix", 10 }, { "dl_fb", 30 },
                { "rv_on", 1 }, { "rv_algo", aura::Hall }, { "rv_decay", 2.2f }, { "rv_predelay", 50 }, { "rv_mix", 16 } })),

            P ("Ballade: Stor hall", with (clean, {
                { "c1_on", 1 }, { "c1_mode", 2 }, { "c1_thresh", -18 }, { "c1_ratio", 2.5f }, { "sc_amount", 50 }, { "sc_balance", -30 },
                { "sa_on", 1 }, { "sa_mode", 1 }, { "sa_drive", 2 }, { "sa_air", 11 }, { "eq7_on", 1 }, { "eq7_gain", 3 },
                { "dl_on", 1 }, { "dl_mode", 1 }, { "dl_note", 8 }, { "dl_mix", 10 }, { "dl_fb", 35 },
                { "rv_on", 1 }, { "rv_algo", aura::Hall }, { "rv_decay", 3.2f }, { "rv_predelay", 60 }, { "rv_mix", 22 } })),

            P ("Singer-songwriter: Naturlig", with (clean, {
                { "st_amount", 30 }, { "c1_on", 1 }, { "c1_mode", 2 }, { "c1_thresh", -17 }, { "c1_ratio", 2 }, { "sc_amount", 35 }, { "sc_balance", -40 },
                { "ds_amount", 45 }, { "sa_on", 1 }, { "sa_drive", 1 }, { "sa_air", 6 },
                { "rv_on", 1 }, { "rv_algo", aura::Chamber }, { "rv_decay", 1.4f }, { "rv_mix", 12 } })),

            P ("Jazz: Varm og nær", with (clean, {
                { "eq1_freq", 70 }, { "eq2_on", 1 }, { "eq2_freq", 180 }, { "eq2_gain", 1.5f }, { "eq8_on", 1 }, { "eq8_freq", 14000 },
                { "c1_on", 1 }, { "c1_mode", 2 }, { "c1_thresh", -17 }, { "c1_ratio", 2 }, { "sc_amount", 30 }, { "sc_balance", -50 }, { "ds_amount", 40 },
                { "sa_on", 1 }, { "sa_mode", 1 }, { "sa_drive", 0 }, { "rv_on", 1 }, { "rv_algo", aura::Room }, { "rv_decay", 1.2f }, { "rv_mix", 12 } })),

            P ("Country: Slapback", with (clean, {
                { "c1_on", 1 }, { "c1_mode", 1 }, { "c1_thresh", -18 }, { "c1_ratio", 2.5f }, { "sc_amount", 45 }, { "sa_on", 1 }, { "sa_mode", 0 }, { "sa_drive", 3 },
                { "dl_on", 1 }, { "dl_mode", 1 }, { "dl_sync", 0 }, { "dl_time", 110 }, { "dl_fb", 8 }, { "dl_mix", 16 }, { "dl_pingpong", 0 },
                { "rv_on", 1 }, { "rv_algo", aura::Plate }, { "rv_decay", 1.2f }, { "rv_mix", 10 } })),

            P ("Elektronisk: Hard tune", with (clean, {
                { "pt_on", 1 }, { "pt_scale", Minor }, { "pt_key", 9 }, { "pt_amount", 100 }, { "pt_speed", 0 }, { "pt_human", 0 }, { "pt_vibrato", 0 },
                { "c1_on", 1 }, { "c1_mode", 0 }, { "c1_thresh", -18 }, { "c1_ratio", 2.5f }, { "sc_amount", 60 }, { "sa_on", 1 }, { "sa_mode", 3 }, { "sa_drive", 5 }, { "sa_air", 19 },
                { "dm_on", 1 }, { "dm_mode", 2 }, { "dm_amount", 20 }, { "dl_on", 1 }, { "dl_note", 6 }, { "dl_mix", 12 }, { "dl_fb", 40 },
                { "rv_on", 1 }, { "rv_algo", aura::Plate }, { "rv_decay", 2.0f }, { "rv_mix", 15 } })),

            P ("Tonekorreksjon: Naturlig", with (clean, {
                { "pt_on", 1 }, { "pt_scale", Major }, { "pt_amount", 70 }, { "pt_speed", 80 }, { "pt_human", 50 }, { "pt_vibrato", 100 } })),

            P ("Harmoni: Ters og kvint", with (clean, {
                { "hm_on", 1 }, { "pt_scale", Major }, { "hm1_on", 1 }, { "hm1_int", 8 }, { "hm1_pan", -55 }, { "hm2_on", 1 }, { "hm2_int", 10 },
                { "hm2_pan", 55 }, { "hm2_gain", -8 }, { "rv_on", 1 }, { "rv_mix", 14 } })),

            P ("Harmoni: Kor (4 stemmer)", with (clean, {
                { "hm_on", 1 }, { "pt_scale", Major }, { "hm_human", 55 }, { "hm1_on", 1 }, { "hm1_int", 8 }, { "hm2_on", 1 }, { "hm2_int", 4 },
                { "hm3_on", 1 }, { "hm3_int", 10 }, { "hm3_pan", -85 }, { "hm4_on", 1 }, { "hm4_int", 0 }, { "hm4_pan", 85 },
                { "dm_on", 1 }, { "dm_mode", 2 }, { "dm_amount", 20 }, { "rv_on", 1 }, { "rv_algo", aura::Hall }, { "rv_decay", 2.4f }, { "rv_mix", 20 } })),

            P ("Effekt: Telefon", {
                { "eq_on", 1 }, { "eq1_on", 1 }, { "eq1_freq", 450 }, { "eq1_slope", 2 }, { "eq8_on", 1 }, { "eq8_freq", 3200 }, { "eq8_slope", 2 },
                { "eq5_on", 1 }, { "eq5_freq", 1500 }, { "eq5_gain", 5 }, { "sa_on", 1 }, { "sa_mode", 4 }, { "sa_drive", 18 },
                { "c1_on", 1 }, { "c1_mode", 3 }, { "c1_thresh", -18 }, { "c1_ratio", 4 }, { "lm_on", 1 } }),

            P ("Effekt: Robot", with (clean, {
                { "pt_on", 1 }, { "pt_scale", Chromatic }, { "pt_amount", 100 }, { "pt_speed", 0 }, { "pt_human", 0 }, { "pt_vibrato", 0 },
                { "pt_formant", -3 }, { "dm_on", 1 }, { "dm_mode", 1 }, { "dm_amount", 35 }, { "dm_rate", 3 } })),

            P ("Effekt: Kast (delay og reverb)", with (clean, {
                { "dl_on", 1 }, { "dl_throwonly", 1 }, { "dl_note", 8 }, { "dl_fb", 45 }, { "dl_mix", 45 }, { "dl_duck", 30 },
                { "rv_on", 1 }, { "rv_throwonly", 1 }, { "rv_algo", aura::Hall }, { "rv_decay", 4.0f }, { "rv_mix", 45 } })),

            P ("Tale: Podcast", with (clean, {
                { "gt_on", 1 }, { "gt_thresh", -55 }, { "gt_range", 12 }, { "br_on", 1 }, { "br_reduce", 10 }, { "pl_on", 1 },
                { "lv_on", 1 }, { "st_amount", 50 }, { "c1_on", 1 }, { "c1_mode", 2 }, { "c1_thresh", -18 }, { "c1_ratio", 2.5f }, { "sc_amount", 60 }, { "ds_amount", 55 },
                { "eq2_on", 1 }, { "eq2_freq", 140 }, { "eq2_gain", 1.5f }, { "lm_ceiling", -1.5f } })),

            P ("Tale: Radio", with (clean, {
                { "gt_on", 1 }, { "pl_on", 1 }, { "lv_on", 1 }, { "c1_on", 1 }, { "c1_mode", 1 }, { "c1_thresh", -19 }, { "c1_ratio", 3 }, { "c2_on", 1 }, { "c2_mode", 3 },
                { "c2_thresh", -14 }, { "c2_ratio", 3 }, { "sc_amount", 70 }, { "sa_on", 1 }, { "sa_mode", 3 }, { "sa_drive", 6 }, { "eq2_on", 1 }, { "eq2_gain", 3 }, { "eq6_on", 1 },
                { "eq6_gain", 3 } })),

            P ("Bakgrunnsvokal: Myk og bred", with (clean, {
                { "eq1_freq", 150 }, { "eq8_on", 1 }, { "eq8_freq", 12000 }, { "ds_amount", 80 }, { "ds_range", 14 }, { "sc_amount", 60 },
                { "dm_on", 1 }, { "dm_mode", 2 }, { "dm_amount", 40 }, { "dm_width", 100 }, { "width", 140 },
                { "rv_on", 1 }, { "rv_algo", aura::Hall }, { "rv_decay", 2.2f }, { "rv_mix", 22 } })),

            P ("Opptak: Rydd opp", {
                { "br_on", 1 }, { "pl_on", 1 }, { "gt_on", 1 }, { "gt_range", 15 }, { "st_on", 1 }, { "st_amount", 45 },
                { "eq_on", 1 }, { "eq1_on", 1 }, { "eq1_freq", 80 }, { "ds_on", 1 }, { "ds_amount", 45 }, { "lm_on", 1 } }),
        };
    }
}
