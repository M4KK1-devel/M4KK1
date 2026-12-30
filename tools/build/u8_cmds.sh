#!/bin/bash
# U8 regression: glob expansion, the new text tools, symlinks, exit status,
# and the man pages that were just written for them.
set -u
cd /mnt/f/M4KK1
ISO=$(ls -t output/m4kk1_*cmd-only*.iso | head -1)
LOG=/tmp/u8_cmds.log
rm -f "$LOG"
echo "iso: $ISO"

{
  sleep 20
  printf 'root\n';      sleep 2
  printf '123456\n';    sleep 6

  echo '### setup' >&2
  printf 'mkdir -p /tmp/u8/d1/d2\n';  sleep 2
  printf 'echo alpha > /tmp/u8/a.txt\n'; sleep 2
  printf 'echo beta > /tmp/u8/b.txt\n';  sleep 2
  printf 'cd /tmp/u8\n';              sleep 2
  printf 'pwd\n';                     sleep 2

  echo '### glob' >&2
  printf 'echo *\n';                  sleep 2
  printf 'ls *.txt\n';                sleep 2
  printf 'echo */*\n';                sleep 2
  printf 'echo */\n';                 sleep 2
  printf "echo '*.txt'\n";            sleep 2
  printf 'ls -d */\n';                sleep 2
  printf 'ls ?.txt\n';                sleep 2

  echo '### text tools' >&2
  echo "sed 's/a/A/g' a.txt"
  sleep 2
  echo 'cat a.txt b.txt | sort'
  sleep 3
  echo 'cat a.txt b.txt | sort -r'
  sleep 3
  echo "printf 'x\nx\ny\n' | sort | uniq -c"
  sleep 3
  echo "cat a.txt | tr a-z A-Z"
  sleep 3
  echo "cat a.txt | tr -d 'a'"
  sleep 3
  echo 'wc -l a.txt'
  sleep 2
  echo 'wc -c a.txt'
  sleep 2

  echo '### printf' >&2
  echo "printf '%s-%d\n' ab 7"
  sleep 2
  echo "printf '%s\n' a b c"
  sleep 2
  echo "printf '%s\t%s\n' k v"
  sleep 2

  echo '### glob with slash' >&2
  echo 'echo */*'
  sleep 2
  echo 'ls d1/*'
  sleep 3
  echo 'du'
  sleep 3
  echo 'ls *.txt'
  sleep 2
  echo 'ls -l'
  sleep 3

  echo '### find / du / which' >&2
  printf 'find . -type d\n';          sleep 3
  printf "find . -name '*.txt'\n";    sleep 3
  printf 'du -a\n';                   sleep 3
  printf 'which ls\n';                sleep 2
  printf 'which sed\n';               sleep 2
  printf 'which nosuch\n';            sleep 2

  echo '### symlink' >&2
  printf 'ln -s /usr/bin mybin\n';    sleep 2
  printf 'ls -l\n';                   sleep 3
  printf 'ls mybin\n';                sleep 3

  echo '### name tools + seq' >&2
  printf 'basename /usr/bin/m4sh\n';  sleep 2
  printf 'basename /etc/rc.conf .conf\n'; sleep 2
  printf 'dirname /usr/bin/m4sh\n';   sleep 2
  printf 'seq 3\n';                   sleep 2
  printf 'seq 2 2 8\n';               sleep 2
  printf "echo hi | tee /tmp/u8/t.out\n"; sleep 3
  printf 'cat /tmp/u8/t.out\n';       sleep 2

  echo '### exit status' >&2
  printf 'true; echo $?\n';           sleep 2
  printf 'false; echo $?\n';          sleep 2
  printf 'false || echo OR-OK\n';     sleep 2
  printf 'true && echo AND-OK\n';     sleep 2
  printf 'false && echo NOT-HERE\n';  sleep 2

  echo '### man pages' >&2
  printf 'man sed\n';                 sleep 5
  printf 'man find\n';                sleep 5
  printf 'man sort\n';                sleep 5
  printf 'man ln\n';                  sleep 5
  printf 'man m4sh\n';                sleep 5

  echo '### redirect cleanliness' >&2
  echo 'ls -l > /tmp/l.txt'
  sleep 3
  echo 'cat /tmp/l.txt'
  sleep 3
  echo 'man sed > /tmp/mm.txt'
  sleep 4
  echo 'head -n 5 /tmp/mm.txt'
  sleep 3

  echo '### /dev/null and stderr' >&2
  echo 'echo hello > /dev/null'
  sleep 2
  echo 'cat /dev/null'
  sleep 2
  echo 'ls /dev'
  sleep 2
  echo 'ls /nonexistent 2> /tmp/e.txt'
  sleep 3
  echo 'cat /tmp/e.txt'
  sleep 3
  echo 'ls /nonexistent > /dev/null 2>&1'
  sleep 3
  echo 'echo survived'
  sleep 2

  echo '### cleanup' >&2
  printf 'cd /\n';                    sleep 2
  printf 'rm -rf /tmp/u8\n';          sleep 3
  printf 'ls /tmp\n';                 sleep 3
} | timeout 240 qemu-system-i386 -cdrom "$ISO" -m 2048 \
    -nographic -serial mon:stdio -no-reboot -display none > "$LOG" 2>&1

echo "=== log size: $(wc -c < "$LOG") bytes ==="
