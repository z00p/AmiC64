/* AmiC64 phase 2: KVICE's cartridge code calls mem_direct_tabs_refresh() (c64mem.c, x64 only) after a
 * memory config change, to rebuild its direct RAM/ROM read tables. c64memsc.c has no such tables, so
 * for x64sc there is nothing to refresh. */
void mem_direct_tabs_refresh(void)
{
}
