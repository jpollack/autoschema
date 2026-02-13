# Label slow tests so they can be excluded with: ctest -LE slow
set_tests_properties(LargeInputTest.HundredThousandRecords PROPERTIES LABELS "slow")
