# Apresentação SEA

Abrir **index.html** num browser. Tudo funciona offline, incluindo Reveal.js e os SVG. A apresentação tem 18 slides e estados adicionais (fragmentos) nos slides 6 e 14.

- Setas ou espaço: avançar/recuar.
- F: fullscreen; Esc: sair do fullscreen.
- O: overview (o/O).
- T: alternar fundo claro/escuro.
- guiao.md: notas por slide e tempos (cerca de 14 min + 1 min de margem).

## Exportar para PDF
Abrir index.html?print-pdf no Chrome, usar Ctrl+P, guardar como PDF, margens nenhumas e gráficos de fundo ativos. Os estados dos fragmentos aparecem em páginas separadas. A exportação não conserva animações. O ficheiro apresentacao.pdf é uma cópia estática da versão atual e deve ser regenerado depois de alterar as fotografias ou os slides.

## Fotografias
Colocar os ficheiros com estes nomes em assets/fotos/ e recarregar a página. O placeholder é substituído automaticamente pela imagem se existir:
- tx.jpeg — comando TX completo, com LCD, dois joysticks e botões.
- rx.jpeg — módulo RX, breadboard, alimentação e os quatro servos.
- lcd.jpeg — pormenor do LCD ligado, no menu RX settings ou Mixing presets.
- diagnostico-tx.jpeg — captura do terminal real TX (dashboard).
- diagnostico-rx.jpeg — captura do terminal real RX.

Se necessário, ajustar as legendas e os textos em gerar-apresentacao.py. Os ficheiros index.html, estilo.css e apresentacao.js também são editáveis diretamente. Executar python3 gerar-apresentacao.py para regenerar o HTML e guião a partir da fonte. Se editar index.html diretamente, não regenerar sem incorporar as alterações.

## Diagramas
Os SVG são gerados a partir dos diagramas reais do projeto. atualizar-diagramas.py usa pdflatex e poppler-utils. Cria duas versões da mesma geometria das tasks para revelar o diagnóstico sem deslocamento. Não altera os diagramas originais. A arquitetura histórica e a atual têm as mesmas dimensões, permitindo comparar a posição dos blocos.

A apresentação distingue os testes físicos anteriores dos testes de host da revisão final. Não afirma resultados medidos de latência, jitter, consumo ou alcance.
