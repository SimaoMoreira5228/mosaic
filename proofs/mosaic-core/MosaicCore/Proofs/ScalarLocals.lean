import MosaicCore.Proofs.ScalarRun

namespace MosaicCore

def exitsOf (env : List (Var × Addr)) : List Task :=
  env.map fun p => Task.exitScope p.2

theorem locals_body_vars (ls : List (Var × Expr)) (K : Stmt) {y : Var}
    (hy : y ∈ (ls.foldr (fun (x, e) acc => Stmt.letIn x e acc) K).vars) :
    y ∈ (ls.flatMap fun p => p.2.vars) ++ K.vars := by
  induction ls with
  | nil => simpa using hy
  | cons p rest ih =>
    obtain ⟨x, e⟩ := p
    simp only [List.foldr_cons, Stmt.vars, List.mem_append, List.mem_filter] at hy
    simp only [List.flatMap_cons, List.mem_append]
    rcases hy with he | ⟨hb, _⟩
    · exact Or.inl (Or.inl he)
    · have hrest := ih hb
      simp only [List.mem_append] at hrest
      rcases hrest with hrest | hK
      · exact Or.inl (Or.inr hrest)
      · exact Or.inr hK

theorem run_locals_s (sigs : List Sig) (later : List Var) (K : Stmt)
    (hK : ∀ y ∈ K.vars, y ∈ later) :
    ∀ (ls : List (Var × Expr)) (σ σ1 : AState) (c : Config),
      bindLocals sigs later ls σ = .ok σ1 → (∀ p ∈ ls, p.2.scalar = true) →
      SInv σ ((ls.flatMap fun p => p.2.vars) ++ later) c → c.result = none →
      ∃ cK, Reaches sigs
        (c.withKs (Task.run (ls.foldr (fun (x, e) acc => Stmt.letIn x e acc) K) ::
          exitsOf c.env)) (cK.withKs (Task.run K :: exitsOf cK.env)) ∧
        SInv σ1 later cK ∧ cK.result = none
  | [], σ, σ1, c, h, _, hI, hres => by
    simp only [bindLocals, pure_ok] at h
    subst h
    exact ⟨c, Reaches.refl _, by simpa using hI, hres⟩
  | (x, e) :: ls, σ, σ1, c, h, hs, hI, hres => by
    unfold bindLocals at h
    simp only [Except.bind_eq_ok', require_ok] at h
    obtain ⟨_, hnone, t, ht, hrest⟩ := h
    have hsc : e.scalar = true := hs (x, e) (by simp)
    have hxσ : x ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hnone)
    have hvars : ∀ y ∈ e.vars, y ∈ ((x, e) :: ls).flatMap (fun p => p.2.vars) ++ later :=
      fun y hy => by simp [hy]
    let body : Stmt := ls.foldr (fun (x, e) acc => Stmt.letIn x e acc) K
    obtain ⟨hst, v, hev, hsv⟩ := scalar_eval sigs
      (c := c.withKs (Task.run body :: exitsOf c.env)) (held := []) (live := _)
      hres [] e t hsc ((hI.withKs _).mono (by
        intro y hy
        simp only [List.mem_append] at hy
        rcases hy with hy | hy
        · exact hvars y hy
        · simp only [List.flatMap_cons, List.mem_append] at ⊢ hy
          rcases hy with hy | hy
          · exact Or.inl (Or.inr hy)
          · exact Or.inr hy))
      (by
        intro y hy
        change y ∈ (Task.run body :: exitsOf c.env).flatMap Task.vars ++ [] at hy
        simp only [List.append_nil, List.flatMap_cons, Task.vars, List.mem_append] at hy
        rcases hy with hy | hy
        · have hv := locals_body_vars ls K hy
          simp only [List.mem_append] at hv
          rcases hv with hv | hv
          · exact List.mem_append.mpr (Or.inl hv)
          · exact List.mem_append.mpr (Or.inr (hK y hv))
        · obtain ⟨task, ht, hyt⟩ := List.mem_flatMap.mp hy
          obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht
          simp [Task.vars] at hyt) ht
    have s1 := step_run_let sigs c (exitsOf c.env) x e body v hev
    let c1 : Config := (c.withMN (c.mem.set c.next (some v)) (c.next + 1)).withEnv
      ((x, c.next) :: c.env)
    have hxe : x ∉ c.env.map Prod.fst := hI.keys_fresh hxσ
    have hpush : SInv ((x, ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩) :: σ)
        ((ls.flatMap fun p => p.2.vars) ++ later) c1 := by
      refine hI.push (c1 := c1) hxσ (v := v) ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩ rfl rfl rfl
        rfl ?_ ?_
      · rcases hsv with ⟨ht', k, rfl⟩ | ⟨m, r, ht', rfl, hc⟩
        · exact Or.inl ⟨ht', k, rfl⟩
        · refine Or.inr ⟨m, r, ht', rfl, ?_⟩
          have hl : loansFor t.ty t.loans = t.loans := by
            rw [ht']
            cases m <;> simp [loansFor, Ty.hasBorrow, Mode.refTy]
          rw [hl]
          apply hc.of_lookup
          · intro z b hz
            have hzx : z ≠ x := fun e => hxe (e ▸ key_of_lookup _ _ _ hz)
            show List.lookup z ((x, c.next) :: c.env) = some b
            rw [lookup_cons_ne x z _ _ hzx]
            exact hz
          · intro z j hz
            have hzx : z ≠ x := fun e => hxσ (e ▸ key_of_lookup _ _ _ hz)
            rw [lookup_cons_ne x z _ _ hzx]
            exact hz
      · intro y hy
        exact Or.inr (by simp [hy])
    rw [hst] at hrest
    obtain ⟨cK, hr, hIK, hresK⟩ := run_locals_s sigs later K hK ls _ σ1 c1 hrest
      (fun p hp => hs p (List.mem_cons_of_mem _ hp)) hpush hres
    exact ⟨cK, Reaches.step s1 hr, hIK, hresK⟩

end MosaicCore
