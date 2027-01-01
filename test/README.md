Test suite
==========

What you see here is the unit and integration tests (there's no clear
difference, integration is relative) for libpqxx.  There's a separate `fuzz`
directory for fuzz tests.

The _numbered_ tests (`test01` to `test90`) are ancient.  Once upon a time I
marked each libpqxx function with the numbers of tests that exercised it.  One
day I may get around to moving all the most basic testing into the more modern
tests named after the functionality.


Code notes
----------

Sometimes the tests do nasty things that you wouldn't want applications to do,
exactly because these are tests and they're meant to probe the edges and poke
the corners.  Nevertheless these tests go through all the same static analysis
as the rest of the library, which means you'll see a lot of suppression of
unwanted warnings.  A lot of those are false positives, too.

The tests heavily rely on required headers already being included directly
or indirectly by libpqxx headers.  This is intentional.  Please do not bug me
with "you should include `<cstdlib>` here, it's cleaner!"
