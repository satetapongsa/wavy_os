export LANG=C.UTF-8 PAGER=less LESS=-R EDITOR=${EDITOR:-nano} WAVY_LIB=/system/lib
case ":$PATH:" in *:/usr/local/sbin:*) ;; *) export PATH="/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin" ;; esac
[ -d "$HOME/.local/bin" ] && export PATH="$HOME/.local/bin:$PATH"
