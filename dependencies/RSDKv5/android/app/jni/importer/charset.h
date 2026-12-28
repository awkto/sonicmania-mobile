// Android has no way to ask for the character set before version 8, and libarchive then drops every name
// with letters outside ASCII from 7z and zip files. It is always UTF-8.
#define HAVE_LOCALE_CHARSET 1
#define locale_charset() "UTF-8"
