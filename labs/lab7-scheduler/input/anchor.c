/* Keep the shared RX/R/RW linker layout nonempty for all six tiny payloads. */
/* Four bytes plus NUL keep the existing read-only anchor size unchanged. */
static const char marker[] = "SCHD";
static volatile unsigned char initialized = 1;
static volatile unsigned char zero_filled;

void oslab_workload_anchor(void) {
  zero_filled = (unsigned char)marker[initialized];
}
