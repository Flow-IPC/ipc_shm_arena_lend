/* Flow-IPC: SHM-jemalloc
 * Copyright (c) 2023 Akamai Technologies, Inc.; and other contributors.
 * Each commit is copyright by its respective author or author's employer.
 *
 * Licensed under the MIT License:
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE. */

/// @file
#pragma once

#include "ipc/shm/arena_lend/jemalloc/ipc_arena.hpp"
#include "ipc/shm/arena_lend/jemalloc/detail/jemalloc_fwd.hpp"
#include <utility>

namespace ipc::shm::arena_lend::jemalloc::detail
{

// Types.

/**
 * This is the `friend` facade of Ipc_arena that exposes `private` APIs hidden from public user by providing
 * public access to them; this is used internally by Flow-IPC components (as of this writing `Shm_session`) that
 * hold an Ipc_arena and need access to a small privileged interface not intended for external users.
 *
 * @see arena_lend::detail::Owner_spc_impl, a similar facade for use by code that is generic with respect to the
 *      arena type (and hence cannot name Ipc_arena specifically).
 */
struct Ipc_arena_dtl
{
  // Data.

  /// Direct-initializable wrapped object.  Access `public` API through this reference; `private` API via `*this`.
  Ipc_arena& m_base;

  // Methods.

  /**
   * See Ipc_arena counterpart.
   * @param args
   *        See above.
   * @return See above.
   */
  template<typename... Args>
  bool add_shm_pool_listener(Args&&... args);

  /**
   * See Ipc_arena counterpart.
   * @param args
   *        See above.
   * @return See above.
   */
  template<typename... Args>
  bool remove_shm_pool_listener(Args&&... args);
}; // struct Ipc_arena_dtl

// Template implementations.

template<typename... Args>
bool Ipc_arena_dtl::add_shm_pool_listener(Args&&... args)
{
  return m_base.add_shm_pool_listener(std::forward<Args>(args)...);
}

template<typename... Args>
bool Ipc_arena_dtl::remove_shm_pool_listener(Args&&... args)
{
  return m_base.remove_shm_pool_listener(std::forward<Args>(args)...);
}

} // namespace ipc::shm::arena_lend::jemalloc::detail
