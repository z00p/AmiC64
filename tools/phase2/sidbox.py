"""sidbox.py <KVICE src> <out dir>: reSID's fast mode with each voice averaged over the step, and four fixes.

reSID's fast (delta_t) clocking reads each voice once a sample: at AmiC64's 2x rate every 22 C64 cycles or
so. The harmonics of a pulse or a sawtooth above half that rate fold back as false tones, which no filter
after it can take out again. Here the voice's D/A output is averaged over the cycles since the last sample
instead, exactly, from running sums of the D/A table (25 Dec 2026; chosen by ear and by measuring).

Only what goes to the filter changes. The oscillators, OSC3, sync, the noise register and the saved
state are reSID's own. Noise mixed with other waveforms, the test bit and waveform 0 keep reSID's reading.
Off (amic64_sid_box = 0), the output is reSID's, sample for sample (tools/sidbench hash).

The fixes, on whatever amic64_sid_box says (25 and 26 Dec 2026, tools/sidbench/sidregs.cc checks them):
- ENV3 ($D41C): only the one-cycle clocking set the value a program reads, so in the fast mode it was
  whatever the memory held. The fast mode has no such pipeline: a read gives the envelope counter.
- The 8580 in the fast mode keeps a write until the next clock, to be a cycle late as the chip is. A second
  write before that clock took its place, and a register read changed its value: with the SID not clocked
  (fast-forward, fast loads) all but the last write were lost. Now the waiting one goes in first. When the
  SID is clocked nothing is ever waiting by then, so normal play is the same, sample for sample.
- The fast envelope keeps the one-cycle model's time. It took a step every rate_period cycles where the model
  takes rate_period + 1 (the rate counter goes from 1 to rate_period, then a cycle to notice), and a gate
  change at once where the model takes 2 or 3 cycles. Small, but it settles whether a note starts at once or
  after the ADSR delay, so whole notes came out wrong (IK+: 15% of the time). Gate changes and the last cycles
  of a step are now clocked one at a time, the rest in one go.
- Loading a state writes the registers first, and a gate that differed from the SID's own left a gate change
  waiting: two cycles after the load a held note started again. What the state doesn't hold is now cleared,
  and a gate change or a step half done is finished in what is saved.

And quicker, with the same output to the sample (26 Dec 2026, tools/sidbench/sidsame.sh):
- The filter runs 8 rounds a sample, used or not. Most games never use it, and with nothing going in it comes to rest:
  once a round moves no charge and changes nothing, the ones left can't either, so they are skipped.
- The filter's and the external filter's values stay in registers over the rounds.
- An envelope at its sustain level or at zero goes round in the same cycle until a write: its time is added up (owed)
  and made good, less the whole cycles, before anything that writes or saves it (settle).
- With no voice synced (nearly always) the oscillators go in one step without looking for the next sync point.

This writes a copy of resid/*.cc and *.h into <out dir>, patched in wave.h, wave.cc, voice.h, envelope.h, envelope.cc,
filter8580new.h, extfilt.h, sid.h and sid.cc;
KVICE itself stays as it is and sidbox.cmake swaps the copies into the source lists.
All sums fit in 32 bits: positions are 24-bit accumulator values, taken to 1/4096 of a table step for short
spans and to 1/256 for long ones (box_shift), and a span is at most 64 cycles.
"""
import glob
import os
import sys

DECL = '''
public:
  // AmiC64 sidbox.py: the D/A output averaged over the cycles of a step
  static int box_cum[2][8][(1 << 12) + 2];      // running sums of the D/A output over a wave table
  int box_sum;                                  // D/A output * accumulator distance, >> box_shift
  int box_len;                                  // accumulator distance >> box_shift
  int box_shift;
  bool box_on;
  void box_start(cycle_count delta_t);
  int box_area(int x0, int x1) const;
  void box_add(int delta_accumulator);
  int box_output() const { return (box_sum + (box_len >> 1))/box_len; }
'''

INLINE = '''
// ----------------------------------------------------------------------------
// AmiC64 sidbox.py: averaging the D/A output over a step.
// ----------------------------------------------------------------------------
RESID_INLINE
void WaveformGenerator::box_start(cycle_count delta_t)
{
  box_on = amic64_sid_box && waveform && waveform <= 0x8 && !test && freq && delta_t <= 64;
  box_sum = box_len = 0;
  box_shift = box_on && (int)freq*delta_t >= 0x40000 ? 4 : 0;
}

// The D/A output summed from accumulator x0 to x1 (within one period, x1 may be 0x1000000).
RESID_INLINE
int WaveformGenerator::box_area(int x0, int x1) const
{
  const int s = box_shift;
  int area = 0;
  if (waveform & 0x4) {
    // Pulse: the output is 0 below the pulse width.
    int p = pw << 12;
    if (x0 < p) {
      int e = x1 < p ? x1 : p;
      area = model_dac[sid_model][0]*((e >> s) - (x0 >> s));
      if (x1 <= p) {
        return area;
      }
      x0 = p;
    }
    if (likely(waveform == 0x4)) {
      return area + model_dac[sid_model][0xfff]*((x1 >> s) - (x0 >> s));
    }
  }
  const int* c = box_cum[sid_model][waveform & 0x7];
  const int i0 = x0 >> 12, i1 = x1 >> 12;
  const int f0 = (x0 & 0xfff) >> s, f1 = (x1 & 0xfff) >> s;
  if (i0 == i1) {
    return area + (c[i0 + 1] - c[i0])*(f1 - f0);
  }
  return area + (c[i0 + 1] - c[i0])*((0x1000 >> s) - f0)
    + ((c[i1] - c[i0 + 1]) << (12 - s)) + (c[i1 + 1] - c[i1])*f1;
}

// Called before the accumulator moves on by delta_accumulator (not for noise).
// reSID's cycles sit at accumulator + freq, + 2*freq...: half a step on is the middle of the first.
RESID_INLINE
void WaveformGenerator::box_add(int delta_accumulator)
{
  int a = ((accumulator ^ (~sync_source->accumulator & ring_msb_mask)) + (freq >> 1)) & 0xffffff;
  while (delta_accumulator) {
    int e = a + delta_accumulator;
    if (unlikely(e > 0x1000000)) {
      e = 0x1000000;
    }
    box_sum += box_area(a, e);
    box_len += (e >> box_shift) - (a >> box_shift);
    delta_accumulator -= e - a;
    a = 0;
  }
}

'''

VOICE = '''
  // AmiC64 sidbox.py: as output(), with the waveform averaged over the step.
  int output_box() {
    return wave.box_on ? (wave.box_output() - wave_zero)*envelope.output() : output();
  }
'''


def sub(text, old, new, name, count=1):
    if text.count(old) != count:
        raise SystemExit('sidbox.py: patch point found %d times in %s: %r' % (text.count(old), name, old[:70]))
    return text.replace(old, new)


REST = '''
  // AmiC64 sidbox.py: at rest (sustain level or zero) until a write; the time not clocked yet
  bool at_rest;
  cycle_count owed;
  void run(cycle_count delta_t);
  void settle();
'''

REST_CODE = '''
// ----------------------------------------------------------------------------
// AmiC64 sidbox.py: as clock(delta_t), but an envelope at rest only has its time added up. At rest it changes
// nothing but its counters, and those come round every rate_period + 1 cycles times exponential_counter_period.
// ----------------------------------------------------------------------------
RESID_INLINE
void EnvelopeGenerator::run(cycle_count delta_t)
{
  if (likely(at_rest)) {
    if (unlikely((owed += delta_t) >= 0x10000000)) {
      settle();
    }
    return;
  }
  clock(delta_t);
}

// Before a write, a saved state or a single cycle: make up the time owed.
RESID_INLINE
void EnvelopeGenerator::settle()
{
  if (at_rest) {
    cycle_count delta_t = owed % ((cycle_count)(rate_period + 1)*(cycle_count)exponential_counter_period);
    owed = 0;
    at_rest = false;
    clock(delta_t);
  }
}
'''

FILTER = '''  // AmiC64 sidbox.py: the values in registers over the rounds, and no more rounds once one moves nothing:
  // with no charge moved vc stays, whatever dt is, and all the rest follows from vc and the inputs.
  const unsigned short* const res_of = f.resonance[res];
  const unsigned short* const hp_of = f.summer + offset + Vi;
  const unsigned short* const vx_of = f.opamp_rev + (1 << 15);
  int lp = Vlp, lp_x = Vlp_x, lp_vc = Vlp_vc, bp = Vbp, bp_x = Vbp_x, bp_vc = Vbp_vc, hp = Vhp;
  // Maximum delta cycles for filter fixpoint iteration to converge
  // is approximately 3.
  cycle_count dt = 3;

  if (sid_model == 0) {
    // MOS 6581: solve_integrate_6581 twice, see there.
    const unsigned int kVddt = f.kVddt, Vw_2 = Vddt_Vw_2;
    const int n = n_snake;
    while (delta_t) {
      if (unlikely(delta_t < dt)) {
        dt = delta_t;
      }
      const int bp0 = bp, hp0 = hp, lp_x0 = lp_x, bp_x0 = bp_x;

      unsigned int gs = kVddt - lp_x, gd = kVddt - bp, gd_2 = gd*gd;
      int kVg = vcr_kVg[(Vw_2 + (gd_2 >> 1)) >> 16] + (1 << 15);
      const int I_lp = n*(int(gs*gs - gd_2) >> 15)
        + int(unsigned(vcr_n_Ids_term[kVg - lp_x] - vcr_n_Ids_term[kVg - bp]) << 15);
      lp_vc -= I_lp*dt;
      lp_x = vx_of[lp_vc >> 15];
      lp = lp_x + (lp_vc >> 14);

      gs = kVddt - bp_x; gd = kVddt - hp; gd_2 = gd*gd;
      kVg = vcr_kVg[(Vw_2 + (gd_2 >> 1)) >> 16] + (1 << 15);
      const int I_bp = n*(int(gs*gs - gd_2) >> 15)
        + int(unsigned(vcr_n_Ids_term[kVg - bp_x] - vcr_n_Ids_term[kVg - hp]) << 15);
      bp_vc -= I_bp*dt;
      bp_x = vx_of[bp_vc >> 15];
      bp = bp_x + (bp_vc >> 14);
      hp = hp_of[res_of[bp] + lp];

      if (!(I_lp | I_bp) && hp == hp0 && bp == bp0 && lp_x == lp_x0 && bp_x == bp_x0) {
        break;
      }
      delta_t -= dt;
    }
  }
  else {
    // MOS 8580: solve_integrate_8580 twice, see there.
    const int Vgt = nVgt, n = n_dac;
    while (delta_t) {
      if (unlikely(delta_t < dt)) {
        dt = delta_t;
      }
      const int bp0 = bp, hp0 = hp, lp_x0 = lp_x, bp_x0 = bp_x;

      unsigned int gs = Vgt - lp_x, gd = bp < Vgt ? Vgt - bp : 0;
      const int I_lp = (n*(int(gs*gs - gd*gd) >> 15)) >> 4;
      lp_vc -= I_lp*dt;
      lp_x = vx_of[lp_vc >> 15];
      lp = lp_x + (lp_vc >> 14);

      gs = Vgt - bp_x; gd = hp < Vgt ? Vgt - hp : 0;
      const int I_bp = (n*(int(gs*gs - gd*gd) >> 15)) >> 4;
      bp_vc -= I_bp*dt;
      bp_x = vx_of[bp_vc >> 15];
      bp = bp_x + (bp_vc >> 14);
      hp = hp_of[res_of[bp] + lp];

      if (!(I_lp | I_bp) && hp == hp0 && bp == bp0 && lp_x == lp_x0 && bp_x == bp_x0) {
        break;
      }
      delta_t -= dt;
    }
  }

  Vlp = lp; Vlp_x = lp_x; Vlp_vc = lp_vc;
  Vbp = bp; Vbp_x = bp_x; Vbp_vc = bp_vc;
  Vhp = hp;
}
'''

EXTFILT = '''  // Maximum delta cycles for the external filter to work satisfactorily
  // is approximately 8.
  // AmiC64 sidbox.py: the values in registers, and the full rounds without working out their factors again.
  const int in = Vi << 11, a = w0lp_1_s7, b = w0hp_1_s17;
  int lp = Vlp, hp = Vhp;

  for (; delta_t >= 8; delta_t -= 8) {
    // Vlp = Vlp + w0lp*(Vi - Vlp)*delta_t;
    // Vhp = Vhp + w0hp*(Vlp - Vhp)*delta_t;
    int dlp = a*(in - lp) >> 4;
    int dhp = b*(lp - hp) >> 14;
    lp += dlp;
    hp += dhp;
  }
  if (delta_t) {
    int dlp = (a*delta_t >> 3)*(in - lp) >> 4;
    int dhp = (b*delta_t >> 3)*(lp - hp) >> 14;
    lp += dlp;
    hp += dhp;
  }
  Vlp = lp;
  Vhp = hp;
}
'''


def tail(t, head, start, new, name):
    """In the function that begins with head: everything from start to its closing brace becomes new."""
    if t.count(head) != 1:
        raise SystemExit('sidbox.py: function found %d times in %s: %r' % (t.count(head), name, head))
    i = t.index(head)
    z = t.index('\n}\n', i) + 3
    a = t.index(start, i, z)
    return t[:a] + new + t[z:]


def envelope(t, name):
    """The fast envelope on the one-cycle model's time."""
    i = t.index('void EnvelopeGenerator::clock(cycle_count delta_t)\n')
    h, b = t[:i], t[i:]
    a = b.index('  if (unlikely(state_pipeline)) {')
    z = b.index('  // Check for ADSR delay bug.')
    b = b[:a] + '''  // AmiC64 sidbox.py: a gate change is a few cycles in the one-cycle model, which settle whether the
  // note starts at once or after the ADSR delay: those are stepped one at a time
  while (unlikely(state_pipeline | envelope_pipeline | exponential_pipeline)) {
    if (!delta_t) {
      return;
    }
    clock();
    --delta_t;
  }

''' + b[z:]
    b = sub(b, '''  int rate_step = rate_period - rate_counter;
  if (unlikely(rate_step <= 0)) {
    rate_step += 0x7fff;
  }
''', '''  // AmiC64 sidbox.py: the counter as the one-cycle model keeps it: 1 after a step, up to rate_period,
  // a cycle to notice (reset_rate_counter), then the step: rate_period + 1 cycles in all
  int rate_step = rate_period + 2 - rate_counter;
  if (unlikely(reset_rate_counter)) {
    rate_step = 1;
  }
  else if (unlikely(rate_step < 2)) {
    rate_step += 0x7fff;
  }
''', name)
    b = sub(b, '''      if (unlikely(rate_counter & 0x8000)) {
        ++rate_counter &= 0x7fff;
      }
      return;
''', '''      if (unlikely(rate_counter & 0x8000)) {
        ++rate_counter &= 0x7fff;
      }
      if (unlikely(delta_t == rate_step - 1)) {
        rate_counter = rate_period;
        reset_rate_counter = true;
      }
      return;
''', name)
    b = sub(b, '''    rate_counter = 0;
    delta_t -= rate_step;
''', '''    if (unlikely(delta_t < rate_step + 3)) {
      // the step takes up to 3 more cycles to go through, and a write may come before that
      delta_t -= rate_step - 1;
      rate_counter = rate_period;
      reset_rate_counter = true;
      do {
        clock();
      } while (--delta_t);
      return;
    }

    rate_counter = 0;
    delta_t -= rate_step;
''', name)
    b = sub(b, '    rate_counter = 0;\n', '    rate_counter = 1;\n    reset_rate_counter = false;\n', name)
    b = sub(b, 'rate_step = rate_period;', 'rate_step = rate_period + 1;', name, 2)
    # at rest: set in the step that finds nothing to do
    b = sub(b, '      if (unlikely(hold_zero)) {\n', '      if (unlikely(hold_zero)) {\n        at_rest = true;   // AmiC64 sidbox.py\n', name)
    b = sub(b, '      set_exponential_counter();\n', '      const bool still = state == DECAY_SUSTAIN && envelope_counter == envelope_before;   // AmiC64 sidbox.py\n'
            '      set_exponential_counter();\n', name)
    b = sub(b, '      switch (state) {\n      case ATTACK:\n', '      const reg8 envelope_before = envelope_counter;\n      switch (state) {\n      case ATTACK:\n', name)
    z = b.index('\n}\n') + 3
    f = b[:z]
    k = f.rindex('    rate_step = rate_period + 1;\n')
    j = f.rindex('    }\n', 0, k)
    b = f[:j] + '      if (still) {\n        at_rest = true;\n      }\n' + f[j:] + REST_CODE + b[z:]
    return sub(h, '  bool reset_rate_counter;\n', '  bool reset_rate_counter;\n' + REST, name) + b


def main():
    src, out = os.path.join(sys.argv[1], 'resid'), sys.argv[2]
    os.makedirs(out, exist_ok=True)
    for path in glob.glob(os.path.join(src, '*.cc')) + glob.glob(os.path.join(src, '*.h')):
        name = os.path.basename(path)
        with open(path, 'rb') as f:
            t = f.read().decode('latin-1').replace('\r\n', '\n')
        if name == 'wave.h':
            t = sub(t, 'namespace reSID\n{\n', '// AmiC64 sidbox.py: average the voices (resid2x_engine.c)\n'
                    'extern "C" int amic64_sid_box;\n\nnamespace reSID\n{\n', name)
            t = sub(t, '\nfriend class Voice;\nfriend class SID;\n};\n', DECL + '\nfriend class Voice;\nfriend class SID;\n};\n', name)
            head = '''// ----------------------------------------------------------------------------
// SID clocking - delta_t cycles.
// ----------------------------------------------------------------------------
RESID_INLINE
void WaveformGenerator::clock(cycle_count delta_t)
'''
            t = sub(t, head, INLINE + head, name)
            i = t.index(head)
            h, b = t[:i], t[i:]
            b = sub(b, '''    reg24 delta_accumulator = delta_t*freq;
''', '''    reg24 delta_accumulator = delta_t*freq;
    // AmiC64 sidbox.py: noise changes where bit 19 goes high, the others are read off the table
    int box_edge = 0, box_at = 0, box_total = 0;
    if (box_on) {
      if (unlikely(waveform == 0x8)) {
        box_total = delta_accumulator;
        box_edge = ((0x080000 - accumulator) & 0xfffff);
        box_edge = (box_edge ? box_edge : 0x100000) - (int)(freq >> 1);
        if (box_edge < 0) {
          box_edge = 0;
        }
      }
      else {
        box_add(delta_accumulator);
      }
    }
''', name)
            b = sub(b, '''      // NB! The two-cycle pipeline delay is only modeled for 1 cycle clocking.
      clock_shift_register();
''', '''      // NB! The two-cycle pipeline delay is only modeled for 1 cycle clocking.
      if (box_total) {
        int at = box_edge < box_total ? box_edge : box_total;
        box_sum += model_dac[sid_model][noise_output]*((at >> box_shift) - (box_at >> box_shift));
        box_at = at;
        box_edge += 0x100000;
      }
      clock_shift_register();
''', name)
            b = sub(b, '''    // Calculate pulse high/low.
    // NB! The one-cycle pipeline delay is only modeled for 1 cycle clocking.
''', '''    if (box_total) {
      box_sum += model_dac[sid_model][noise_output]*((box_total >> box_shift) - (box_at >> box_shift));
      box_len += box_total >> box_shift;
    }

    // Calculate pulse high/low.
    // NB! The one-cycle pipeline delay is only modeled for 1 cycle clocking.
''', name)
            t = h + b
        elif name == 'wave.cc':
            t = sub(t, 'namespace reSID\n{\n', 'extern "C" { int amic64_sid_box = 0; }   // AmiC64 sidbox.py: resid2x_engine.c turns it on\n\nnamespace reSID\n{\n', name)
            t = sub(t, '// DAC lookup tables.\nunsigned short', 'int WaveformGenerator::box_cum[2][8][(1 << 12) + 2];   // AmiC64 sidbox.py\n\n'
                    '// DAC lookup tables.\nunsigned short', name)
            t = sub(t, '    class_init = true;\n', '''    // AmiC64 sidbox.py: running sums of the D/A output
    for (int m = 0; m < 2; m++) {
      for (int w = 0; w < 8; w++) {
        int sum = 0;
        for (int i = 0; i < (1 << 12); i++) {
          box_cum[m][w][i] = sum;
          sum += model_dac[m][model_wave[m][w][i]];
        }
        box_cum[m][w][1 << 12] = box_cum[m][w][(1 << 12) + 1] = sum;
      }
    }

    class_init = true;
''', name)
            t = sub(t, '  sid_model = MOS6581;\n', '  sid_model = MOS6581;\n  box_on = false;\n', name)
        elif name == 'voice.h':
            t = sub(t, '  int output();\n', '  int output();\n' + VOICE, name)
        elif name == 'envelope.h':
            t = envelope(t, name)
        elif name == 'envelope.cc':
            for w in ('writeCONTROL_REG(reg8 control)', 'writeATTACK_DECAY(reg8 attack_decay)', 'writeSUSTAIN_RELEASE(reg8 sustain_release)'):
                w = 'void EnvelopeGenerator::%s\n{\n' % w
                t = sub(t, w, w + '  settle();   // AmiC64 sidbox.py\n  at_rest = false;\n', name)
            t = sub(t, 'void EnvelopeGenerator::reset()\n{\n', 'void EnvelopeGenerator::reset()\n{\n  at_rest = false;   // AmiC64 sidbox.py\n  owed = 0;\n', name)
        elif name == 'sid.h':
            t = sub(t, '    voice[i].envelope.clock();\n', '''    voice[i].envelope.settle();   // AmiC64 sidbox.py
    voice[i].envelope.at_rest = false;
    voice[i].envelope.clock();
''', name)
        elif name == 'filter8580new.h':
            t = tail(t, 'void Filter::clock(cycle_count delta_t, int voice1, int voice2, int voice3)\n',
                     '  // Maximum delta cycles for filter fixpoint iteration to converge\n', FILTER, name)
        elif name == 'extfilt.h':
            t = tail(t, 'void ExternalFilter::clock(cycle_count delta_t, short Vi)\n',
                     '  // Maximum delta cycles for the external filter to work satisfactorily\n', EXTFILT, name)
        elif name == 'sid.cc':
            i = t.index('void SID::clock(cycle_count delta_t)\n')
            h, b = t[:i], t[i:]
            b = sub(b, '''  // Clock and synchronize oscillators.
  // Loop until we reach the current cycle.
''', '''  // AmiC64 sidbox.py: start averaging the voices.
  for (i = 0; i < 3; i++) {
    voice[i].wave.box_start(delta_t);
  }

  // Clock and synchronize oscillators.
  // Loop until we reach the current cycle.
''', name)
            b = sub(b, '  cycle_count delta_t_osc = delta_t;\n  while (delta_t_osc) {\n', '''  cycle_count delta_t_osc = delta_t;
  if (likely(!(voice[0].wave.sync | voice[1].wave.sync | voice[2].wave.sync))) {
    // AmiC64 sidbox.py: nobody to synchronize
    for (i = 0; i < 3; i++) {
      voice[i].wave.clock(delta_t);
    }
    delta_t_osc = 0;
  }
  while (delta_t_osc) {
''', name)
            b = sub(b, '  filter.clock(delta_t, voice[0].output(), voice[1].output(), voice[2].output());\n',
                    '  filter.clock(delta_t, voice[0].output_box(), voice[1].output_box(), voice[2].output_box());\n', name)
            t = h + b
            # saved and loaded states
            i, z = t.index('SID::State SID::read_state()\n{\n'), t.index('// Write state.\n')
            r = sub(t[i:z], '    state.rate_counter[i] = voice[i].envelope.rate_counter;\n', '''    // AmiC64 sidbox.py: a gate change or a step half done isn't in the state: save it done (a few cycles on)
    EnvelopeGenerator envelope = voice[i].envelope;
    envelope.settle();
    while (envelope.state_pipeline | envelope.envelope_pipeline | envelope.exponential_pipeline
           | envelope.reset_rate_counter) {
      envelope.clock();
    }
    state.rate_counter[i] = envelope.rate_counter;
''', name)
            r = sub(r, '  State state;\n  int i, j;\n', '''  State state;
  int i, j;

  if (unlikely(write_pipeline)) {
    write();   // AmiC64 sidbox.py: before the registers are collected
  }
''', name)
            t = t[:i] + r.replace('= voice[i].envelope.', '= envelope.') + t[z:]
            t = sub(t, '    voice[i].envelope.envelope_pipeline = state.envelope_pipeline[i];\n', '''    voice[i].envelope.envelope_pipeline = state.envelope_pipeline[i];
    // AmiC64 sidbox.py: not in the state, and left over from the writes above and from before the load
    voice[i].envelope.state_pipeline = 0;
    voice[i].envelope.exponential_pipeline = 0;
    voice[i].envelope.reset_rate_counter = false;
    voice[i].envelope.at_rest = false;
    voice[i].envelope.owed = 0;
''', name)
            t = sub(t, '    voice[i].envelope.clock(delta_t);\n', '    voice[i].envelope.run(delta_t);   // AmiC64 sidbox.py\n', name)
            # the ENV3 and 8580 write fixes
            t = sub(t, '  write_address = offset;\n  bus_value = value;\n', '''  if (unlikely(write_pipeline)) {
    write();   // AmiC64 sidbox.py: not clocked since the last write: that one first
  }
  write_address = offset;
  bus_value = value;
''', name)
            t = sub(t, 'reg8 SID::read(reg8 offset)\n{\n', '''reg8 SID::read(reg8 offset)
{
  if (unlikely(write_pipeline)) {
    write();   // AmiC64 sidbox.py: before bus_value changes below
  }
''', name)
            t = sub(t, '    bus_value = voice[2].envelope.readENV();\n', '''    if (sampling == SAMPLE_FAST) {
      voice[2].envelope.env3 = voice[2].envelope.envelope_counter;   // AmiC64 sidbox.py
    }
    bus_value = voice[2].envelope.readENV();
''', name)
            t = sub(t, '  extfilt.reset();\n\n  bus_value = 0;\n', '''  extfilt.reset();

  write_pipeline = 0;   // AmiC64 sidbox.py: a write still waiting is forgotten
  bus_value = 0;
''', name)
        with open(os.path.join(out, name), 'wb') as f:
            f.write(t.encode('latin-1'))


main()
