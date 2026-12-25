#include "Presets.h"
#include "params.h"

using namespace err;

// note lengths by index: 0 bar, 1 1/2, 2 1/4, 3 1/4T, 4 1/8, 5 1/8T, 6 1/16, 7 1/16T, 8 1/32, 9 1/32T, 10 1/64, 11 1/128
const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list {
        // ---- first contact ----
        { "First errors", {},
          { { 0, Repeat, "......9-....8..." }, { 0, Skip, "..........9---.." }, { 0, Hang, "...............9" }, { 0, Codec, "..9---..........", },
            { 1, Shuffle, "....9---........" }, { 1, Repeat, "..............9-" }, { 1, Data, "..........9-...." }, { 1, Spin, "............9---" } } },
        // ---- damaged discs ----
        { "Felt-tip disc", { { "click", 3.0f }, { "skip_tracks", 1 }, { "skip_drift", 35.0f }, { "skip_seek", 12.0f }, { "scr_damage", 14.0f }, { "scr_hits", 2 },
                             { "gen_amount", 35.0f }, { "gen_len", 3 }, { "radius", 33.0f } },
          { { 0, Skip, "9-------7---...." }, { 0, Scratch, "6---------------" }, { 0, Codec, "............7---" } } },
        { "Locked groove", { { "rev_sync", 5 }, { "skip_drift", 20.0f }, { "click", 1.0f }, { "scr_damage", 9.0f } },
          { { 0, Skip, "....9-----------" }, { 0, Scratch, "9---------------" } } },
        { "Scratched beyond repair", { { "scr_damage", 26.0f }, { "scr_hits", 5 }, { "scr_dirt", 45.0f }, { "scr_conceal", 1 }, { "click", 0.5f }, { "radius", 27.0f } },
          { { 0, Scratch, "9---------------" }, { 0, Skip, "............8---" } } },
        { "Player without mercy", { { "scr_conceal", 3 }, { "scr_damage", 16.0f }, { "scr_hits", 3 }, { "skip_seek", 25.0f }, { "skip_tracks", 2 }, { "click", 0.0f } },
          { { 0, Scratch, "7-------9-------" }, { 0, Skip, "....9---....8---" } } },
        { "Eccentric disc", { { "spin_mode", 4 }, { "spin_wobble", 45.0f }, { "radius", 58.0f }, { "scr_damage", 8.0f }, { "scr_dirt", 20.0f } },
          { { 0, Spin, "9---------------" }, { 0, Scratch, "9---------------" } } },
        // ---- pads and drones ----
        { "Hung pad", { { "hang_buffer", 5 }, { "hang_scan", 18.0f }, { "hang_spread", 14.0f }, { "click", 14.0f }, { "gen_amount", 55.0f }, { "gen_len", 3 }, { "width", 140.0f } },
          { { 0, Hang, "9-------9-------" } } },
        { "Generation loss", { { "gen_amount", 88.0f }, { "gen_len", 3 }, { "click", 10.0f }, { "cod_kbps", 24.0f }, { "cod_loss", 12.0f }, { "scr_damage", 9.0f }, { "scr_dirt", 15.0f }, { "highcut", 9000.0f } },
          { { 0, Codec, "8---------------" }, { 0, Scratch, "5---------------" }, { 0, Shuffle, "............7---" } } },
        { "Ghost of the pad", { { "listen", 1 }, { "gen_amount", 80.0f }, { "gen_len", 2 }, { "click", 16.0f }, { "shuf_reverse", 60.0f }, { "shuf_octave", 45.0f }, { "shuf_range", 4 },
                                { "width", 160.0f }, { "lowcut", 160.0f } },
          { { 0, Shuffle, "9---....9---...." }, { 0, Hang, "......7-........" } } },
        { "Frozen codec", { { "cod_kbps", 20.0f }, { "cod_loss", 70.0f }, { "cod_frame", 3 }, { "click", 8.0f }, { "gen_amount", 40.0f }, { "width", 130.0f } },
          { { 0, Codec, "9---------------" } } },
        { "Slow collapse", { { "seq_rate", 4 }, { "spin_mode", 0 }, { "spin_time", 0 }, { "click", 12.0f }, { "gen_amount", 60.0f }, { "gen_len", 4 }, { "spin_wobble", 20.0f } },
          { { 0, Spin, "........9-------" }, { 0, Shuffle, "9---............" } } },
        { "Half-speed memory", { { "spin_mode", 3 }, { "spin_time", 2 }, { "click", 12.0f }, { "gen_amount", 45.0f }, { "gen_len", 2 }, { "shuf_reverse", 50.0f } },
          { { 0, Spin, "9-------....9---" }, { 0, Shuffle, "........9---...." } } },
        // ---- rhythm ----
        { "Stutter grid", { { "rep_size", 6 }, { "click", 1.0f } },
          { { 0, Repeat, "..9-..7-..9-6-5-" } } },
        { "Ratchet up", { { "rep_size", 4 }, { "rep_accel", 45.0f }, { "rep_pitch", 1.0f }, { "click", 0.5f } },
          { { 0, Repeat, "........9-------" }, { 1, Repeat, "....9---....9---" } } },
        { "Bouncing ball", { { "rep_size", 2 }, { "rep_accel", 25.0f }, { "rep_decay", 12.0f }, { "click", 1.0f } },
          { { 0, Repeat, "9---------------" } } },
        { "Shuffled tape", { { "shuf_slice", 6 }, { "shuf_range", 3 }, { "shuf_reverse", 25.0f }, { "click", 2.0f }, { "lock", 1 } },
          { { 0, Shuffle, "..9---..9-------" } } },
        { "Dropped packets", { { "seq_rate", 8 }, { "seq_steps", 32 }, { "cod_kbps", 16.0f }, { "cod_loss", 55.0f }, { "cod_garble", 50.0f }, { "cod_frame", 2 }, { "click", 0.0f } },
          { { 0, Codec, "9---....7-..9-......9-----..8-8-" }, { 0, Hang, "......................7-......9-" } } },
        { "Triplet jam", { { "seq_rate", 7 }, { "seq_steps", 24 }, { "rep_size", 7 }, { "rev_sync", 5 } },
          { { 0, Repeat, "...9-....8-....9-......." }, { 0, Skip, "..................9-----" }, { 0, Data, "............7-.........." } } },
        // ---- melody from errors ----
        { "Buffer melody", { { "hang_buffer", 2 }, { "hang_spread", 10.0f }, { "click", 2.0f } },
          { { 0, Hang, "9.7.5.3-..6-8.4-" } } },
        { "Driver crash", { { "hang_buffer", 3 }, { "hang_crackle", 45.0f }, { "click", 0.0f }, { "data_mode", 1 }, { "data_errors", 40.0f }, { "data_bits", 12.0f } },
          { { 0, Hang, "....9-....8---.." }, { 0, Data, "..........7-----" } } },
        // ---- wrong data ----
        { "Telephone from 1991", { { "cod_kbps", 9.0f }, { "cod_frame", 1 }, { "cod_loss", 10.0f }, { "lowcut", 280.0f }, { "highcut", 3400.0f }, { "data_mode", 4 }, { "data_errors", 15.0f }, { "data_rate", 8000.0f } },
          { { 0, Codec, "9---------------" }, { 0, Data, "3---------------" } } },
        { "Corrupt download", { { "cod_kbps", 32.0f }, { "cod_garble", 85.0f }, { "cod_loss", 25.0f }, { "click", 1.0f } },
          { { 0, Codec, "9-------7-------" }, { 0, Repeat, "..............9-" } } },
        { "Wrong endian", { { "data_mode", 3 }, { "data_errors", 60.0f }, { "data_bits", 16.0f }, { "highcut", 9000.0f }, { "click", 0.5f } },
          { { 0, Data, "..5-....7-....4." }, { 0, Repeat, "............9---" } } },
        { "Overflow", { { "data_mode", 2 }, { "data_errors", 70.0f }, { "data_bits", 10.0f }, { "data_rate", 14000.0f } },
          { { 0, Data, "7---..9-....5---" } } },
        // ---- pure signals: these also work on a silent track ----
        { "Sine and silence", { { "listen", 1 }, { "sig_mode", 1 }, { "sig_pitch", 11000.0f }, { "sig_length", 70.0f }, { "sig_level", -8.0f }, { "click", 0.0f }, { "seq_rate", 6 }, { "chain", 1 } },
          { { 0, Signal, "9.....9.1-..9..." }, { 1, Signal, "9..9....1-..9.9." } } },
        { "Barcode", { { "listen", 1 }, { "sig_mode", 5 }, { "sig_length", 12.0f }, { "sig_level", -7.0f }, { "click", 0.0f }, { "seq_rate", 8 }, { "seq_steps", 32 }, { "lock", 2 }, { "seed", 7 }, { "rep_size", 9 } },
          { { 0, Signal, "9..9.9..99....9.9.9..9..9999..9." }, { 0, Repeat, "...........................9----" } } },
        { "Data stream", { { "listen", 1 }, { "sig_mode", 4 }, { "sig_pitch", 9000.0f }, { "sig_length", 1000.0f }, { "sig_level", -12.0f }, { "sig_rate", 9 }, { "click", 0.0f }, { "chain", 1 }, { "hang_buffer", 1 } },
          { { 0, Signal, "9-7-..9.8---..5-" }, { 1, Signal, "9---9-7-6-5-3---" }, { 1, Hang, "..............9-" } } },
        { "Needles and sub", { { "listen", 1 }, { "sig_mode", 1 }, { "sig_pitch", 800.0f }, { "sig_length", 180.0f }, { "sig_level", -5.0f }, { "click", 0.3f }, { "seq_rate", 6 }, { "rep_size", 10 }, { "rep_decay", 6.0f }, { "scr_conceal", 3 } },
          { { 0, Signal, "1-..9.1-....1-9." }, { 0, Repeat, "....9.........9-" }, { 0, Data, "....9.........9." } } },
        { "White grid", { { "listen", 1 }, { "sig_mode", 2 }, { "sig_pitch", 18000.0f }, { "sig_length", 4.0f }, { "sig_rate", 9 }, { "sig_level", -8.0f }, { "click", 0.0f }, { "rep_size", 8 }, { "rep_accel", 30.0f } },
          { { 0, Signal, "9.9-..9.9---9.9." }, { 0, Repeat, "............9---" } } },
        { "Tone over the track", { { "sig_mode", 1 }, { "sig_pitch", 14000.0f }, { "sig_length", 1000.0f }, { "sig_level", -14.0f }, { "sig_rate", 8 }, { "click", 0.0f }, { "hang_buffer", 1 } },
          { { 0, Signal, "..9...8-..9.9..." }, { 0, Hang, ".......9......8-" }, { 0, Data, "....9..........." } } },
        // ---- let it go ----
        { "Slow rot", { { "errors", 38.0f }, { "click", 9.0f }, { "gen_amount", 50.0f }, { "gen_len", 3 }, { "seq_rate", 4 }, { "spin_mode", 3 }, { "shuf_reverse", 40.0f }, { "scr_dirt", 25.0f },
                        { "data_on", 0 }, { "hang_buffer", 5 }, { "hang_scan", 20.0f } }, {} },
        { "Everything fails", { { "errors", 85.0f }, { "click", 0.5f }, { "scr_dirt", 40.0f }, { "cod_loss", 40.0f }, { "cod_garble", 40.0f }, { "hang_crackle", 30.0f }, { "skip_drift", 60.0f },
                                { "rep_accel", 20.0f }, { "data_errors", 30.0f }, { "gen_amount", 25.0f } }, {} },
        { "Four bar story", { { "chain", 2 }, { "click", 2.0f }, { "gen_amount", 20.0f }, { "scr_damage", 14.0f }, { "scr_hits", 3 }, { "rep_accel", 15.0f } },
          { { 0, Codec, "............8---" }, { 1, Skip, "........9---...." }, { 1, Scratch, "9---------------" }, { 2, Shuffle, "9-------........" }, { 2, Hang, "............9-7-" },
            { 3, Repeat, "9---8---7---6---" }, { 3, Data, "........5-------" }, { 3, Spin, "............9---" } } },
        { "Empty (MIDI and pads)", {}, {} },
    };
    return list;
}
