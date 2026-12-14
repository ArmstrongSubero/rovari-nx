/****************************************************************************
 * apps/games/baodoom/port/nx_algorithm.h
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The three parts of <algorithm> the renderer uses, as NuttX has no C++
 * library.
 *
 ****************************************************************************/

#ifndef __BAODOOM_NX_ALGORITHM_H
#define __BAODOOM_NX_ALGORITHM_H

namespace std
{
  template <class T> inline const T &min(const T &a, const T &b)
  {
    return b < a ? b : a;
  }

  template <class T> inline const T &max(const T &a, const T &b)
  {
    return a < b ? b : a;
  }

  template <class T> inline void swap(T &a, T &b)
  {
    T t = a;
    a = b;
    b = t;
  }
}

#endif
