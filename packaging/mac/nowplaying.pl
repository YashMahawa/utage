# Loads Utage's now-playing reader. macOS shares what is playing only with its own programs, and this is one.
require DynaLoader;
my $lib = DynaLoader::dl_load_file($ARGV[0], 0) or die DynaLoader::dl_error();
my $f = DynaLoader::dl_find_symbol($lib, "utage_now_playing") or die DynaLoader::dl_error();
DynaLoader::dl_install_xsub("main::watch", $f);
main::watch();
