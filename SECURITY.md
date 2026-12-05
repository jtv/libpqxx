Reporting Vulnerabilities
=========================

If you may have found a security problem, report it on [the libpqxx GitHub
project](https://github.com/jtv/libpqxx).

You can file an Issue if you are confident that the problem is safe to discuss
in public.  But if you're not, report it [under the "Security and quality"
tab](https://github.com/jtv/libpqxx/security).

If that is not an option, you can reach the author at jtvjtv@gmail.com


What to check first
-------------------

Sometimes the problem is deeper down in the software stack, such as `libpq`.
If the vulnerability is actually in `libpq`, [report it with the core
PostgreSQL project](
    https://www.postgresql.org/docs/current/bug-reporting.html).

_If you can,_ please verify that the vulnerability is still present in the
current version of the `master` branch, and there is no open Pull Request that
covers it.

By the way, bear in mind that libpqxx is ultimately a means of _giving_
applications access to data.  The application itself needs to protect any
sensitive data it can access.  For example, the fact that libpqxx can give the
application access to its own database password or information in the database
is not considered a vulnerability in libpqxx.


Supported versions
------------------

There are no fixed support lifetimes for libpqxx releases.  Backporting fixes
is a pragmatic decision, based not only on the risk but also on the difficulty
of backporting.

So, if a vulnerability is fixed in the latest code but not in the release you
use, feel free to request a backport by filing an Issue, or if you don't want
to advertise your version, file your request privately as a vulnerability
report.  Don't forget to explain any obstacles you (or others!) may face in
upgrading to a patched release of libpqxx.


What to mention
---------------

State the libpqxx version, and if relevant: libpq version, PostgreSQL version,
operating system, etc.

A _minimal reproduction_ can be the most helpful thing: a little bit of code
that demonstrates how the problem can happen.  ("Minimal" is key there: a full
source file will just end up slowing down the fix.  Also, the process of
paring the reproduction down to its minimum usually reveals a lot about the
nature of the problem.)

If it's a bug and you know exactly _how_ it could be exploited by an attacker,
that can sometimes be useful to add, but you don't need to document a full
attack.  A bug is a bug and we want to fix those.


What we're doing already
------------------------

Libpqxx undergoes automated checking for various security problems, using many
tools and services:

* Compilers' built-in sanitizers (more than a dozen, across two compilers
  and several language versions).
* Compilers' built-in static analyzers (dozens across three compilers and
  several language versions).
* Multiple tools built into Valgrind.
* Anthropic's [Project Glasswing](https://www.anthropic.com/glasswing).
* Facebook's [Infer](https://fbinfer.com/) static checker.

These can catch a lot of hazards, but _security is never complete._  Your
contribution is welcome!
