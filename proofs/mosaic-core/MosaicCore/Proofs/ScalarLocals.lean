import MosaicCore.Proofs.ScalarRun

namespace MosaicCore

def exitsOf (env : List (Var × Addr)) : List Task :=
  env.map fun p => Task.exitScope p.2

theorem run_locals_s (sigs : List Sig) (later : List Var) (K : Stmt) :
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
      (hI.withKs _) hres [] e t hsc hvars ht
    have s1 := step_run_let sigs c (exitsOf c.env) x e body v hev
    let c1 : Config := (c.withMN (c.mem.set c.next (some v)) (c.next + 1)).withEnv
      ((x, c.next) :: c.env)
    have hxe : x ∉ c.env.map Prod.fst := hI.keys_fresh hxσ
    have hpush : SInv ((x, ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩) :: σ)
        ((ls.flatMap fun p => p.2.vars) ++ later) c1 := by
      refine hI.push (c1 := c1) hxσ (v := v) ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩ rfl rfl rfl
        rfl ?_ ?_
      · rcases hsv with ⟨ht', k, rfl⟩ | ⟨ht', r, rfl, hc⟩
        · exact Or.inl ⟨ht', k, rfl⟩
        · refine Or.inr ⟨ht', r, rfl, ?_⟩
          have hl : loansFor t.ty t.loans = t.loans := by rw [ht']; simp [loansFor, Ty.hasBorrow]
          show Cover c1 [(Mode.shared, r)] (loansFor t.ty t.loans)
          rw [hl]
          refine hc.of_env fun z b hz => ?_
          have hzx : z ≠ x := fun e => hxe (e ▸ key_of_lookup _ _ _ hz)
          show List.lookup z ((x, c.next) :: c.env) = some b
          rw [lookup_cons_ne x z _ _ hzx]
          exact hz
      · intro y hy
        exact Or.inr (by simp [hy])
    rw [hst] at hrest
    obtain ⟨cK, hr, hIK, hresK⟩ := run_locals_s sigs later K ls _ σ1 c1 hrest
      (fun p hp => hs p (List.mem_cons_of_mem _ hp)) hpush hres
    exact ⟨cK, Reaches.step s1 hr, hIK, hresK⟩

end MosaicCore
