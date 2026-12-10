# Make "import _ivf2" of a type stub relative to the package (see CMakeLists.txt)
file(READ "${STUB}" _text)
string(REPLACE "\nimport _ivf2\n" "\nfrom . import _ivf2\n" _text "${_text}")
file(WRITE "${STUB}" "${_text}")
