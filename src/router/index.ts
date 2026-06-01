import { createRouter, createWebHistory } from 'vue-router';

/**
 * PodTrainer — Router
 *
 * 4 trasy:
 *   /           → DashboardView  (wybór gry)
 *   /settings   → SetupView      (BLE + konfiguracja podów)
 *   /play       → ActiveGameView (ekran aktywnej gry)
 *   /results    → ResultsView    (podsumowanie po Game Over)
 */
const router = createRouter({
  history: createWebHistory(import.meta.env.BASE_URL),
  routes: [
    {
      path: '/',
      name: 'dashboard',
      component: () => import('../views/DashboardView.vue'),
    },
    {
      path: '/settings',
      name: 'settings',
      component: () => import('../views/SetupView.vue'),
    },
    {
      path: '/play',
      name: 'play',
      component: () => import('../views/ActiveGameView.vue'),
    },
    {
      path: '/results',
      name: 'results',
      component: () => import('../views/ResultsView.vue'),
    },
  ],
});

export default router;
