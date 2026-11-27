# ocsh — mini-shell en C

Systèmes d'Exploitation — UIR/ESIN — Projet 3 (Challenging, 19/20)
Groupe : <noms> — groupe de TP <X>

`ocsh` est un interpréteur de commandes écrit en C sous Linux (Ubuntu). Il appelle directement les
appels système du noyau : `fork`, `execvp`, `waitpid`, `pipe`, `dup2`, `sigaction`, `setpgid`, `tcsetpgrp`.

## Fonctionnalités
| Jalon | Ce qui fonctionne |
|---|---|
| 1 REPL | prompt `ocsh> `, read, split on `->`, `fork()` → `execvp()` → `waitpid()` |
| 2 Builtins / aliases / redirections | `go path say info past quit osinfo export unset` · `list show copy move del newdir newfile` · `>` `>>` `<` with `dup2` |
| 3 Pipes / background / signals | `a -> b -> c` · `cmd &` · Ctrl+C (SIGINT) · SIGCHLD reaps children (no zombies) |
| 4 Variables | `N=v` · `$VAR` `${VAR}` `$?` `$!` `$$` · `export` · quotes `'...'` `"..."` |
| 5 Substitution / rc / history | `$(cmd)` and `` `cmd` `` · `~/.ocshrc` · `past` + `~/.ocsh_history` · arrows and Tab completion (readline) |
| 6 Script mode | `./ocsh script.ocsh` with `if / else / fi`, `for / do / done`, `while / do / done` · optional job control `jobs fg bg` (Ctrl+Z) |

## Prérequis (Ubuntu 22.04 / 24.04 ou WSL)
    sudo apt update
    sudo apt install build-essential libreadline-dev git

`libreadline-dev` est optionnel : sans lui, ocsh compile quand même (sans flèches ni Tab).

## Compiler et lancer
    git clone https://github.com/<user>/ocsh.git
    cd ocsh/code
    make            # builds ./ocsh
    ./ocsh          # interactive mode
    ./ocsh examples/demo.ocsh   # script mode
    make test       # 18 automatic tests

## Exemple de session
    ocsh> list
    ocsh> go .. ; path
    ocsh> say hello > f.txt
    ocsh> show f.txt -> wc -l
    1
    ocsh> sleep 10 &
    [1] 4242
    ocsh> osinfo
    Systèmes d'Exploitation -- UIR/ESIN

## Fichiers
    src/main.c      REPL, terminal and signal set-up, readline
    src/parser.c    lexer, quotes, expansion, $(...), parser, run_line
    src/exec.c      fork / execvp / waitpid, pipes, dup2, aliases
    src/builtins.c  go, path, say, info, past, osinfo, export, unset, quit
    src/jobs.c      background jobs, SIGCHLD, jobs / fg / bg
    src/vars.c      shell variables and environment
    src/history.c   past and ~/.ocsh_history
    src/script.c    script mode (if / for / while)

## Conventions
- L’opérateur de pipe est `->` ; `|` est refusé avec un message.
- `2>` (redirection de stderr) n’est pas géré.
- Les tâches de fond sont récupérées par le handler SIGCHLD ; `[n]+ Done` s’affiche avant le prompt suivant.
