Contributing
============

So you want to contribute?  Wonderful!

There are many ways to contribute back to libpqxx:

* Contributing fixes, code, documentation, etc.
* Filing bugs.
* Reporting vulnerabilities.
* Asking questions, which tells us what could be clearer.
* Sponsoring, either as a one-off or on a schedule.
* Inviting the author to conferences and such.
* Telling people about libpqxx.

First thing for all of them: _Your contribution does not need to be perfect._

There are long lists of what "perfect" looks like.  If you have time for that,
it will be appreciated.  But we try to make contribution easy.  This whole
file exists mostly just because some security standards require it.  If you
file a bug, we'll talk to get any further details we need.  If you submit a
patch, we'll ask for any fixes we think it needs, and maybe polish the little
things afterwards.  The process is light, pragmatic, and thus sustainable.

You may want to give the front page at https://www.contribution-guide.org/ a
read.  No need to be "perfect," but below are some ideas on "good":


Filing bugs
-----------

Create an "Issue" [on GitHub](https://github.com/jtv/libpqxx/issues).

Quick checklist:

* What version(s) of libpqxx?
* _Minimal reproduction:_ What is the absolute minimum, stand-alone code or
  information that will reproduce the problem?
* Operating system, compiler (and version), C++ language version, PostgreSQL
  version, build system used for building libpqxx... _if you think they may be
  relevant._


Submitting patches
------------------

Create a "Pull Request" [on GitHub](https://github.com/jtv/libpqxx/pulls).

You are and will remain the _author_ of your contribution, and it deserves
_credit,_ but I beg you not to claim separate _copyright._  It just complicates
things.

Quick checklist:

* Sign off each commit (e.g. using `git commit -s`).
* What's the problem you're solving?  Could be as little as "this is just
  nicer" or as much as "here's a crash I resolved."
* Is the material you're contributing yours to share?
* Is it clear to someone who doesn't have much time, or hasn't just been
  knee-deep in the subject like you probably have?
* Tests!  Really, really helpful if you include a test.
* If the diff is over 200 lines, please please try to break it down into
  smaller patches.  Not always possible, but soooo much better.
* Try to follow the existing style.

The signoff is your "signature" under the [Developer Certificate of Origin](
    https://developercertificate.org/
) or DCO.  It says that you are legally entitled to contribute those changes
to the project.  You'll need it on every commit, but there are ways of adding
it later if you forget.  (More details are [available on the Internet](
    https://www.secondstate.io/articles/dco/
).)


Reporting vulnerabilities
-------------------------

Many bugs can be used as attack vectors, so don't sweat the distinction too
much.  If you're not sure whether it's a "vulnerability" or just a "bug," and
you could imagine it being used to attack applications using libpqxx, then
just call it a potential vulnerability.

See `SECURITY.md` for more guidance on reporting these.


The Dreaded AI Section
----------------------

What's the project's policy on AI-generated contributions?  In a word: "Meh."

We can't stop you from using LLMs to generate code.  We can't generally even
_know_ whether you did.  So why get worked up over it?

So the patch gets judged on its merits, not on what you say about how you made
it.  If that means we get too many patches, we'll just have to get lazier and
stricter about accepting them.
