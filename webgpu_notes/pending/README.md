# Notes waiting to go into TASKS.md

`TASKS.md` is edited only by the lead, at merge. A worker writes one file here instead, `<board task id>.md`, on its own branch,
so two workers never conflict.

    ## Section
    where it belongs: §2.93, or a new §4 entry, or a §3 trap

    ## Text
    what to put there, ready to paste

    ## Closes
    the entries that are now done, if any

At merge the lead moves the text into `TASKS.md`, gives it its section or trap number, and deletes the file. A file still here after
its branch has landed was forgotten: fold it in.
