#if defined(NSMBW_TEST_NO_ENTRY)
extern "C" int SomeOtherExport() { return 0; }
#else
extern "C" int NsmbwGameMain() { return NSMBW_TEST_RETURN; }
#endif
