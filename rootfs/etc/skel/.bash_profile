[ -r ~/.bashrc ] && . ~/.bashrc
[ -t 1 ] && [ "$SHLVL" = 1 ] && [ "$TERM" != linux ] && cat /etc/motd.th   # the text console cannot draw Thai
