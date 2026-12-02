# TinyCC (libtcc)

O relógio compila no próprio aparelho a tradução C gerada a partir do disco do
jogador (bring your own ROM). Quem faz isso é o libtcc, empacotado no APK como
`libtcc.so`: uma biblioteca compartilhada separada, que pode ser substituída.

- Projeto: TinyCC, https://repo.or.cz/tinycc.git (espelho:
  https://github.com/TinyCC/tinycc)
- Revisão: `43c7708b85681a2fd4451c8a541af4494a8919b2`, a mesma usada pelo
  FFTARecomp no Wear OS.
- `source.zip`: o fonte upstream completo e sem modificação, com SHA-256
  `f660447b16d6e0efe27ba8a9122aa45ee950f84b574eeb8dd1e86bc8ad34c0ea`.
  O `tinycc.cmake` confere esse hash antes de compilar.
- Licença: LGPL-2.1-or-later. O texto está em `COPYING` (cópia do arquivo
  upstream) e nos cabeçalhos de cada arquivo-fonte.

## O que este projeto acrescenta

- `tinycc.cmake` extrai o `source.zip` na pasta de build e gera o `config.h`
  para o alvo: arm64 ou arm (Android armeabi-v7a, EABI) no relógio e x86_64
  nos testes do desktop. Depois compila o `libtcc.c` como `libtcc.so`. Só são
  usados objetos relocáveis e a ligação em memória; ficam desligados os
  caminhos de sistema, o backtrace e o bounds checking.
- `tccdefs_.h` é o `include/tccdefs.h` do upstream convertido em string C pelo
  próprio conversor upstream (`conftest.c` com `-DC2STR`). Fica aqui para que
  o cross-build do Android não precise de ferramenta no host. Para gerar de
  novo, a partir da pasta extraída do `source.zip`:

  ```bash
  cc -DC2STR conftest.c -o c2str && ./c2str include/tccdefs.h tccdefs_.h
  ```

Nenhum código do jogo, ROM ou save está nesta pasta.

## Substituir a biblioteca

O `libmgsnative.so` usa o libtcc apenas pela API pública de `libtcc.h`
(`tcc_new`, `tcc_set_options`, `tcc_add_file`, `tcc_output_file`,
`tcc_relocate` com um argumento, `tcc_get_symbol`, `tcc_add_symbol`,
`tcc_set_error_func`, `tcc_delete`) e carrega o `libtcc.so` de forma dinâmica.
Uma versão modificada e compatível pode substituir o `libtcc.so` do APK. Se
ela mudar o código gerado, o cache selado é refeito: a identidade do
compilador entra no selo (`compilerIdentity()` em
`engine/mgsByo/src/translation_cache.cpp`).

Qualquer distribuição binária deste projeto deve levar esta pasta junto ou
oferecer o mesmo fonte no mesmo local de download.
