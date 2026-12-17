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

#pragma once

#include "ipc/shm/arena_lend/jemalloc/ipc_arena.hpp"
#include <utility>

namespace ipc::shm::arena_lend::jemalloc::test
{

/*
 * Ipc_arena with its `private` items, of interest to white-box tests, made accessible to subclasses.
 * Ipc_arena declares this class (and nothing else in test code) a `friend`.  A test should subclass this, not
 * Ipc_arena; a `protected` item below can then be used directly or made `public` with a `using` declaration
 * (write `using Ipc_arena_privileged::start;`, not `using Ipc_arena::start;`: the latter names the `private` item).
 *
 * Friendship is not inherited; hence each exposed item is listed here explicitly.
 */
class Ipc_arena_privileged :
  public Ipc_arena
{
protected:
  /*
   * Forwards to the (`private`) Ipc_arena ctor.
   *
   * @param ctor_args
   *        See Ipc_arena ctor.
   */
  template<typename... Ctor_args>
  explicit Ipc_arena_privileged(Ctor_args&&... ctor_args);

  using Ipc_arena::destroy;
  using Ipc_arena::start;
  using Ipc_arena::get_jemalloc_memory_manager;
  using Ipc_arena::create_shm_pool;
  using Ipc_arena::optional_remove_shm_pool;
  using Ipc_arena::remove_shm_pool;
  using Ipc_arena::commit_memory_pages;
  using Ipc_arena::decommit_memory_pages;
  using Ipc_arena::purge_forced_memory_pages;
  using Ipc_arena::split_memory_pages;
  using Ipc_arena::merge_memory_pages;
}; // class Ipc_arena_privileged

template<typename... Ctor_args>
Ipc_arena_privileged::Ipc_arena_privileged(Ctor_args&&... ctor_args) :
  Ipc_arena(std::forward<Ctor_args>(ctor_args)...)
{
}

} // namespace ipc::shm::arena_lend::jemalloc::test
