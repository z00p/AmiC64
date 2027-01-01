/* a reSID state, word by word: P(field) for single ones, P3(field) for one a voice. In sid_snapshot_state_t and in reSID's own
 * State the fields have the same names, so the 68k and the PPC each turn theirs into the same words from this one list. */
#define PS_STATE(P, P3) \
    P(bus_value) P(bus_value_ttl) P3(accumulator) P3(shift_register) P3(rate_counter) P3(rate_counter_period) \
    P3(exponential_counter) P3(exponential_counter_period) P3(envelope_counter) P3(envelope_state) P3(hold_zero) \
    P3(envelope_pipeline) P3(shift_pipeline) P3(shift_register_reset) P3(floating_output_ttl) P3(pulse_output) \
    P(write_pipeline) P(write_address) P(voice_mask)
