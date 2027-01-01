<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref } from 'vue'
import { screen } from './screens'

defineOptions({ inheritAttrs: false })
const props = defineProps({ t: { type: Object, required: true }, language: { type: String, required: true } })

const tab = ref(0)
const item = ref(0)
const tabs = ref([])
const items = computed(() => props.t.tour[tab.value].items)
const shown = computed(() => items.value[item.value])

// It goes round by itself while it can be seen and nobody is pointing at it. Choosing a screen stops it there.
const section = ref(null)
const playing = ref(!matchMedia('(prefers-reduced-motion: reduce)').matches)
const seen = ref(false)
const held = ref(false)
const running = computed(() => playing.value && seen.value && !held.value)
let observer
onMounted(() => {
  observer = new IntersectionObserver(([entry]) => { seen.value = entry.isIntersecting }, { threshold: 0.4 })
  observer.observe(section.value)
})
onBeforeUnmount(() => observer.disconnect())

const following = computed(() => {
  const last = item.value + 1 === items.value.length
  const to = last ? (tab.value + 1) % props.t.tour.length : tab.value
  return { tab: to, item: last ? 0 : item.value + 1 }
})
// Loaded ahead, so it comes at once.
const ahead = computed(() => screen(props.t.tour[following.value.tab].items[following.value.item].screen, props.language))

function show(to) {
  tab.value = to.tab
  item.value = to.item
  nextTick(() => {
    // The rows scroll sideways on a phone, and only they should.
    for (const button of [tabs.value[tab.value], section.value.querySelector('.items [aria-pressed="true"]')]) {
      const row = button.parentElement
      row.scrollTo({ left: button.offsetLeft - row.offsetLeft - (row.clientWidth - button.clientWidth) / 2, behavior: 'smooth' })
    }
  })
}

function open(to, focus = false) {
  playing.value = false
  show({ tab: (to + props.t.tour.length) % props.t.tour.length, item: 0 })
  if (focus) nextTick(() => tabs.value[tab.value].focus({ preventScroll: true }))
}

function choose(i) {
  playing.value = false
  show({ tab: tab.value, item: i })
}

function onKey(event) {
  const step = { ArrowLeft: -1, ArrowRight: 1 }[event.key]
  if (!step) return
  event.preventDefault()
  open(tab.value + step, true)
}
</script>

<template>
  <section ref="section" class="tour" :class="{ running }" v-bind="$attrs">
    <h2>{{ t.tourTitle }}</h2>
    <div class="tabs">
      <button type="button" class="bumper" :aria-label="t.previous" @click="open(tab - 1)">LB</button>
      <div role="tablist" :aria-label="t.tourTitle" @keydown="onKey">
        <button v-for="(entry, i) in t.tour" :id="`tab-${i}`" :key="i" ref="tabs" type="button" role="tab" :aria-selected="tab === i"
          :tabindex="tab === i ? 0 : -1" aria-controls="tour-panel" @click="open(i)">{{ entry.tab }}</button>
      </div>
      <button type="button" class="bumper" :aria-label="t.next" @click="open(tab + 1)">RB</button>
      <button type="button" class="play" :aria-label="playing ? t.pause : t.play" :title="playing ? t.pause : t.play" @click="playing = !playing">
        <svg viewBox="0 0 24 24" width="20" height="20" aria-hidden="true"><path :d="playing ? 'M7 5h3v14H7zM14 5h3v14h-3z' : 'M8 5l11 7-11 7z'" fill="currentColor" /></svg>
      </button>
    </div>
    <div id="tour-panel" class="panel" role="tabpanel" :aria-labelledby="`tab-${tab}`" @mouseenter="held = true" @mouseleave="held = false">
      <div class="items">
        <button v-for="(entry, i) in items" :key="entry.screen" type="button" :aria-pressed="item === i" @click="choose(i)">
          {{ entry.name }} <kbd v-if="entry.button" :class="entry.button">{{ entry.button }}</kbd>
          <span v-if="playing && item === i" class="left" @animationend="show(following)" />
        </button>
      </div>
      <figure>
        <div class="stage">
          <Transition name="slide">
            <img :key="shown.screen" class="screen" :src="screen(shown.screen, language)" :alt="shown.name" width="1280" height="720">
          </Transition>
        </div>
        <figcaption>{{ shown.text }}</figcaption>
      </figure>
      <link v-if="seen" rel="prefetch" as="image" :href="ahead">
    </div>
    <p class="note">{{ t.tourNote }}</p>
  </section>
</template>
