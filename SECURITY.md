Reporting Vulnerabilities
=========================

Where possible, report any security problems as Issues on the libpqxx Github
project: https://github.com/jtv/libpqxx

These issues are visible to the public.  If a vulnerability is too serious to
discuss in public, contact the author at jtvjtv@gmail.com.


What to check first
-------------------

Please verify that the vulnerability is still present in the current version
of the `master` branch, and there is no open Pull Request that covers it.

There are no fixed support lifetimes.  If the vulnerability is fixed in the
latest code but not in the release you use, feel free to request a backport by
filing an Issue.  We will decide pragmatically whether it is feasible, so don't
forget to explain any obstacles you may face in upgrading to a patched version
of libpqxx.

On a sidenote, bear in mind that libpqxx is ultimately a means of _giving_
applications access to data.  The application itself needs to protect any
sensitive data it can access.  For example, the fact that libpqxx can give the
application access to a password that it used to log into the database is
_not_ considered a vulnerability in libpqxx.


What we're doing already
------------------------

Libpqxx undergoes automated checking for various security problems, using many
tools and services:

* Compilers' built-in sanitizers (more than a dozen, across two compilers
  and several language versions).
* Compilers built-in static analyzers (dozens across three compilers and
  several language versions).
* Multiple tools built into Valgrind.
* Anthropic's Project Glasswing.
* Facebook's Infer static checker.
