# Interactive settings for bash
case $- in *i*) ;; *) return ;; esac
HISTSIZE=5000
HISTFILESIZE=10000
HISTCONTROL=ignoreboth
shopt -s histappend checkwinsize
PROMPT_COMMAND='history -a'
PS1='\[\e[1;34m\]\w\[\e[0m\] \[\e[36m\]❯\[\e[0m\] '
alias ls='ls --color=auto'
alias ll='ls -lah'
alias grep='grep --color=auto'
[ -r /usr/share/bash-completion/bash_completion ] && . /usr/share/bash-completion/bash_completion
