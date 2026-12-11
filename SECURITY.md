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


What versions we support
------------------------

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


What to keep in mind
--------------------

Security for a library like libpqxx can be a complicated question: it's not the
_library_ that needs to be secure, but the _application._

Some vulnerabilities only occur in highly unusual applications, such as one
that lets outside users enter SQL statements.  That would be a very bad idea
unless the application isolates and controls the environment very tightly.  In
a situation like that, you can't do much to prevent abuse at the level where
libpqxx sits.  And so the solution to a vulnerability like that may be just to
document "don't do this unless you really know what you're doing," or even to
decide that the risk isn't worth addressing.

When it comes to libpqxx security, we assume that parts of the application
itself are not trying to circumvent its own security, and the run-time
environment is set up with appropriate care.  At the other end, the application
should ensure that it's really connecting to a PostgreSQL server and not a
fake.


What happens next
-----------------

Expect a reply within a week, typically much faster.  Bear in mind this is a
small project: it's mostly "best effort" from just one or two people in their
spare time.  A clear, self-contained report is appreciated, but be prepared
for a conversation.

If you've found a clear-cut bug, we'll want to fix it regardless of whether
it's an actual exploitable vulnerability (though of course if it is, it gets
priority).  So aspects like the severity and potential fallout of the bug may
not even matter!  They matter mostly for determining whether a fix is worth
the trouble, and how to handle disclosure.

Do you feel the vulnerability needs to be registered as a CVE?  Then please
explain the need in your report.

Assuming there's a code or documentation fix, we'll aim to get it released
within 60 days.  It may be committed initially under a muted description like
"fixed a crash" or "compute this in a different order."  The idea is not to
scream from the rooftops that everyone may be open to attack before a fixed
version is available.  (Modern AI may make this practice moot; we'll see.)

Once we publish a release containing the fix, the release notes will say that
there are particular security fixes and it's important to upgrade.


What we're doing already
------------------------

Libpqxx undergoes automated checking for various security problems, using many
tools and services. These are run in automated CI, for every pull request and
every subsequent batch of changes pushed to a pull request:

* Compilers' built-in sanitizers (more than a dozen, across two compilers
  and several language versions).
* Compilers' built-in static analyzers (dozens across three compilers and
  several language versions).
* Multiple tools built into Valgrind.
* Anthropic's [Project Glasswing](https://www.anthropic.com/glasswing).
* Facebook's [Infer](https://fbinfer.com/) static checker.
* GitHub's [Dependabot](https://github.com/dependabot).
* CodeQL

CI runs against multiple compilers (gcc, clang, Microsoft Visual Studio),
multiple versions of the C++ language, and multiple operating systems.

All this can catch a lot of hazards, but _security is never complete._  Your
contribution is welcome!
