# Lista de palavras do teclado

`pt.bin` tem palavras do português, a frequência de cada uma e um modelo de letras calculado delas. É gerado por `tools/gen_words.py` a partir dos dados do [wordfreq 3.1.1](https://github.com/rspeer/wordfreq), de Robyn Speer, e **não** segue a licença MIT do resto do repositório: fica sob a [Creative Commons Atribuição-CompartilhaIgual 4.0](https://creativecommons.org/licenses/by-sa/4.0/deed.pt-br), a mesma da origem.

Mudanças em relação à origem: só as cerca de 24 mil palavras mais comuns, sem palavras que são do inglês, sem palavrões, sem grafias sem acento de palavras acentuadas ("nao"), com alguns termos de tecnologia a mais.

O wordfreq reúne dados de: Google Books Ngrams (http://books.google.com/ngrams), Leeds Internet Corpus, Wikipedia, ParaCrawl, OPUS OpenSubtitles 2018 (http://www.opensubtitles.org/), SUBTLEX (Marc Brysbaert e colegas, dados livres) e estatísticas do Twitter.

Citação: Robyn Speer (2022). rspeer/wordfreq: v3.0. Zenodo. https://doi.org/10.5281/zenodo.7199437
