## Сборка
make
make debug
make clean
## Запуск
./mysh
./mysh -c 'echo hello | tr a-z A-Z'
./mysh < script.sh
./mysh --dump-tokens -c 'echo "a b" | cat'
./mysh --dump-ast -c '(echo a; echo b) > out.txt'
## Тестирование
bash tests/run_tests.sh