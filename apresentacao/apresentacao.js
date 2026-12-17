/* Navegação offline. Esc pertence ao browser. */
function loadPhotos() {
  document.querySelectorAll('.photo-box[data-photo]').forEach(box => {
    if (box.querySelector('img')) return;
    const image = new Image();
    image.alt = box.querySelector('span')?.textContent || 'Fotografia da montagem';
    image.onload = () => box.appendChild(image);
    image.src = box.dataset.photo;
  });
}
Reveal.initialize({
  width: 1280, height: 720, margin: 0, center: false, hash: true,
  controls: false, progress: true, keyboardCondition: e => e.key !== 'Escape',
  scrollActivationWidth: null, jumpToSlide: false,
  pdfSeparateFragments: true,
  transition: 'fade', autoAnimate: true, autoAnimateDuration: 0.85,
  autoAnimateEasing: 'ease-in-out', autoAnimateUnmatched: false
}).then(() => { loadPhotos(); document.documentElement.dataset.ready = 'true'; });
window.addEventListener('keydown', e => {
  if (e.ctrlKey || e.altKey || e.metaKey || e.repeat || !Reveal.isReady()) return;
  if (e.target.isContentEditable || /^(INPUT|TEXTAREA|SELECT)$/.test(e.target.tagName || '')) return;
  const key = e.key.toLowerCase();
  if (key === 'o') {
    e.preventDefault(); e.stopImmediatePropagation();
    Reveal.toggleOverview();
  } else if (key === 't') document.body.classList.toggle('dark');
}, true);
