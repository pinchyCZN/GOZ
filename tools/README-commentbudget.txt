GATES OF ZENDECON                                              Tool Note

   copied from spin tools/README-commentbudget.txt (itself from rupture)


                        THE COMMENT BUDGET


1.  Why it exists

   CLAUDE.md rule 10 says what a comment has to earn. It does not say
   HOW MUCH, and that is the half that gets broken: a file already
   dense with comment reads as licence to add more, so each change
   arrives with a larger comment-to-code ratio than the last. goz.c is
   17,000 lines and the densest file in the port; it is the evidence
   of the problem, not the house style.

2.  Running it

       py -3.10 tools/commentbudget.py            the working tree
       py -3.10 tools/commentbudget.py --reduce   a reduction pass
       py -3.10 tools/commentbudget.py --inline   only the in-body rule
       py -3.10 tools/commentbudget.py --blocks   oversized blocks
       py -3.10 tools/commentbudget.py --selftest prove the rule fires

   It reads `git diff -U0' in BOTH repositories - N:/DEV/GOZ and
   Gearlynx_src/ - plus every untracked .c/.h/.cpp/.py, counted as
   wholly added. It reports per file and in total the NET comment and
   code lines, added minus removed, and exits non-zero when net
   comment exceeds net code.

   NET, NOT ADDED: replacing a fourteen-line comment with a six-line
   one is a reduction and reports as one.

   --blocks lists every run of comment lines longer than twelve. It
   is ADVISORY and always exits zero.

3.  The one-to-one rule

   Net comment may not exceed net code. It is arbitrary and that is
   the point: a number cannot be argued with the way "is this comment
   earning its place" can. Hitting it is the signal to move the
   explanation to docs/ (docs/README.txt 4) and leave a
   one-line pointer - never to delete something true.

   tools/ is under the in-body rule but not the ratio: a tool's
   docstring is its only documentation.

   A .h over its own budget is reported, not failed: a header's code
   is a signature and its comment the contract. It still counts in
   the TOTAL, so a header cannot become where explanations hide.

4.  The in-body rule

   A RATIO CANNOT CATCH THE THING THAT GOES WRONG MOST: a three-line
   fix carrying a paragraph. So a comment line INDENTED INSIDE A
   FUNCTION BODY is refused, however short, in:

       o anything under tools/
       o anything in Gearlynx_src/ (none of it is a transcription)
       o any port function whose header says OURS, or names no guest
         origin at all

   It goes in that function's header comment, or the notes.

   EXEMPT: a provenance marker line (ORIGIN, OURS, // FUN_xxxx), and
   the body of a TRANSCRIBED port function - one whose header names
   its guest origin (ORIGIN, FUN_xxxx, Guest $xxxx) or whose name
   carries the address (FUN_0699, ai_box_7771). A note about the
   original 6502 is worth nothing three files from the line it is
   about.

   WHICH FUNCTION ENCLOSES A LINE IS NOT THE NEAREST MARKER ABOVE IT.
   A transcribed body carries guest addresses of its own, so the check
   walks up to the definition and reads the comment run above THAT.

5.  The reduction gate

   --reduce requires net comment to be NEGATIVE and ignores the code
   delta. The default gate permits growth on purpose, which is the
   wrong test for a pass whose only job is to shrink the comment. A
   file whose comments the diff does not touch is neutral.

6.  What it cannot see

   o A comment that is simply wrong. The budget is blind to truth.
   o The same fact in two files. Rule 9's one-fact-one-home is not a
     count.
   o A Python docstring. It is counted as code.
