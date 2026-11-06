import MosaicCore.Proofs.ScalarCond
import MosaicCore.Proofs.StmtLet

namespace MosaicCore

theorem exitVar_free {σ σ' : AState} {live : List Var} {ghost : List Loan} {x : Var}
    (h : exitVar σ live ghost x = .ok σ') :
    loansConflict σ live [] Mode.exclusive [⟨Root.frame x, []⟩] none = false := by
  unfold exitVar at h
  cases hl : σ.lookup x with
  | none => simp [hl, throw, throwThe, MonadExceptOf.throw] at h
  | some info =>
    simp only [hl, Except.bind_eq_ok', require_ok, pure_ok] at h
    obtain ⟨_, _, _, _, _, hfree, _⟩ := h
    simpa using hfree

theorem step_run_let (sigs : List Sig) (c : Config) (rest : List Task) (x : Var) (init : Expr)
    (body : Stmt) (v : Val)
    (hev : evalExpr sigs (c.withKs (Task.run body :: rest)) [] [] init =
      some ⟨v, c.mem, c.next, []⟩) :
    step sigs (c.withKs (Task.run (.letIn x init body) :: rest)) =
      some ((((c.withMN (c.mem.set c.next (some v)) (c.next + 1)).withEnv
        ((x, c.next) :: c.env))).withKs (Task.run body :: Task.exitScope c.next :: rest)) := by
  have hdef : step sigs (c.withKs (Task.run (.letIn x init body) :: rest)) =
      (evalExpr sigs (c.withKs (Task.run body :: rest)) [] [] init).bind fun p =>
        some (((c.withMN (p.mem.set p.next (some p.value)) (p.next + 1)).withEnv
          ((x, p.next) :: c.env)).withKs
            (p.consumed.map Task.consumeVal ++ Task.run body :: Task.exitScope p.next :: rest)) :=
    rfl
  rw [hdef, hev]
  rfl

theorem run_let_s (sigs : List Sig) (σ σ' : AState) (live : List Var) (x : Var) (init : Expr)
    (body : Stmt) (hsc : init.scalar = true)
    (hbody : ∀ σb σ1, checkStmt sigs σb live body = .ok σ1 → SRun sigs σb σ1 live body)
    (h : checkStmt sigs σ live (.letIn x init body) = .ok σ') :
    SRun sigs σ σ' live (.letIn x init body) := by
  obtain ⟨hnone, t, ht, σ1, hb, hexit⟩ := letIn_inv h
  intro c rest hI hres hrest
  have hxσ : x ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hnone)
  have hvars : ∀ y ∈ init.vars, y ∈ (Stmt.letIn x init body).vars ++ live := fun y hy => by
    simp [Stmt.vars, hy]
  obtain ⟨hst, v, hev, hsv⟩ := scalar_eval sigs (c := c.withKs (Task.run body :: rest))
    (held := []) (live := body.vars ++ live) hres [] init t hsc
    (by
      apply SInv.mono ((hI.withKs _).add_fresh hxσ) ?_
      intro y hy
      simp only [List.mem_cons]
      simp only [List.mem_append] at hy
      rcases hy with hy | hy | hy
      · exact Or.inr (hvars y hy)
      · simp only [Stmt.vars, List.mem_append, List.mem_filter, bne_iff_ne, ne_eq]
        by_cases hyx : y = x
        · exact Or.inl hyx
        · exact Or.inr (Or.inl (Or.inr ⟨hy, hyx⟩))
      · exact Or.inr (List.mem_append.mpr (Or.inr hy)))
    (by
      intro y hy
      change y ∈ (Task.run body :: rest).flatMap Task.vars ++ [] at hy
      simp only [List.append_nil, List.flatMap_cons, Task.vars, List.mem_append] at hy
      rcases hy with hy | hy
      · exact List.mem_append.mpr (Or.inl hy)
      · exact List.mem_append.mpr (Or.inr (hrest y hy))) ht

  rw [hst] at hb
  have s1 := step_run_let sigs c rest x init body v hev
  let c1 : Config := (c.withMN (c.mem.set c.next (some v)) (c.next + 1)).withEnv
    ((x, c.next) :: c.env)
  have hxe : x ∉ c.env.map Prod.fst := hI.keys_fresh hxσ
  have hpush : SInv ((x, ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩) :: σ)
      (body.vars ++ live) c1 := by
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
      by_cases hyx : y = x
      · exact Or.inl hyx
      · refine Or.inr ?_
        rcases List.mem_append.mp hy with hy | hy
        · refine List.mem_append.mpr (Or.inl ?_)
          simp only [Stmt.vars, List.mem_append, List.mem_filter, bne_iff_ne, ne_eq]
          exact Or.inr ⟨hy, hyx⟩
        · exact List.mem_append.mpr (Or.inr hy)
  obtain ⟨c3, hr3, hI3, he3, hres3, hde3⟩ := hbody _ σ1 hb c1 (Task.exitScope c.next :: rest) hpush hres
    (fun y hy => by simpa [Task.vars] using hrest y (by simpa [Task.vars] using hy))
  have henv3 : c3.env = (x, c.next) :: c.env := he3
  have hk3 := hI3.keys
  rw [henv3] at hk3
  cases σ1 with
  | nil => simp at hk3
  | cons e σ0 =>
    obtain ⟨y1, i1⟩ := e
    simp only [List.map_cons, List.cons.injEq] at hk3
    obtain ⟨rfl, _⟩ := hk3
    obtain ⟨c4, hr4, hI4, he4, hres4, hde4⟩ := exit_scope_s sigs c3 rest hI3 henv3 (by simp [hres3])
      (fun y hy => hrest y hy) (exitVar_free hexit)
    obtain ⟨_, _, _, rfl⟩ := exitVar_inv hexit
    rw [filter_head hI3.nodup]
    exact ⟨c4, Reaches.step s1 (Reaches.trans hr3 hr4), hI4, he4,
      by rw [hres4, hres3], by rw [hde4, hde3]; rfl⟩

end MosaicCore
