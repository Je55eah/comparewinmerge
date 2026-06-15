\# Installation \& Build Instructions



\## Installing the pre-built plugin



1\. Download `comparewinmerge.dll` from the \[latest release](../../releases/latest).

2\. Create the folder:

&#x20;  ```

&#x20;  %APPDATA%\\Notepad++\\plugins\\comparewinmerge\\

&#x20;  ```

3\. Copy `comparewinmerge.dll` into that folder.

4\. Restart Notepad++.

5\. The \*\*Compare with WinMerge\*\* menu will appear under \*\*Plugins\*\*.



> \*\*Note:\*\* Notepad++ must be the 64-bit version. The DLL will not load in 32-bit Notepad++.



\---



\## Building from source



\### Requirements



\- Visual Studio 2026 (Community edition is fine)



\### Steps



1\. Clone or download the repository.

2\. Open `winmergeplusplus.slnx` in Visual Studio 2022.

3\. Set the configuration to \*\*Release | x64\*\*.

4\. Build the solution (\*\*Ctrl+Shift+B\*\*).

5\. The output DLL will be at:

&#x20;  ```

&#x20;  comparewinmerge\\x64\\Release\\comparewinmerge.dll

&#x20;  ```

6\. Follow the installation steps above to deploy it.



\### Notes



\- The dialog is built in memory at runtime; no `.rc` file is compiled.

### Credits



The plugin was built by modifying the plugin example source files which are published by Don HO don.h@free.fr here:

https://github.com/npp-plugins/plugintemplate





