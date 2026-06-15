\# Compare with WinMerge — Notepad++ Plugin



A lightweight Notepad++ plugin that lets you compare files using WinMerge directly from the editor.



\## What it does



Adds a \*\*Compare with WinMerge\*\* menu under Plugins with two commands:



\### Compare two files

Opens a dialog listing all files currently open in Notepad++. Check up to two files and click \*\*WinMerge\*\* to compare them.



The dialog pre-selects files intelligently based on your clipboard:

\- \*\*Two filenames on the clipboard\*\* — launches WinMerge immediately, no dialog

\- \*\*One filename on the clipboard\*\* — pre-selects that file and the currently active file

\- \*\*No filenames on the clipboard\*\* — pre-selects the currently active file



\### Compare with clipboard

Compares the active file against whatever text is currently on the clipboard. The clipboard content is written to a temporary file (with the same extension as the active file so WinMerge uses the right syntax highlighting), then WinMerge opens with both. If the clipboard is empty, WinMerge opens with just the active file.



\## Requirements



\- \[Notepad++](https://notepad-plus-plus.org/) (64-bit)

\- \[WinMerge](https://winmerge.org/) installed in a standard location, or registered in the Windows registry

