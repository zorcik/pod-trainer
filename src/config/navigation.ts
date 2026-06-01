import {
  Squares2X2Icon,
  LinkIcon,
} from '@heroicons/vue/24/outline';

export interface DrawerEntry {
  path: string;
  label: string;
  className?: string;
  icon?: any;
}

/**
 * Wpisy nawigacji dla PodTrainer.
 * Używane przez bottom tab bar w App.vue.
 */
export const drawerEntries: DrawerEntry[] = [
  {
    path: '/',
    label: 'Gry',
    className: '',
    icon: Squares2X2Icon,
  },
  {
    path: '/settings',
    label: 'Połączenie',
    className: '',
    icon: LinkIcon,
  },
];
