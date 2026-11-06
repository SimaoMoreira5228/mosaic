import MosaicCore.Proofs.StmtAssignPlace

namespace MosaicCore

theorem exit_scope_any (sigs : List Sig) (c : Config) (rest : List Task) (x : Var) (a : Addr)
    (info : VarInfo) (σ0 : AState) (env0 : List (Var × Addr)) (fl : Cnt)
    (hI : Inv ((x, info) :: σ0) c fl) (henv : c.env = (x, a) :: env0)
    (hres : (c.result.map Val.refs).getD [] = []) :
    ∃ c', Reaches sigs (c.withKs (Task.exitScope a :: rest)) (c'.withKs rest) ∧ Inv σ0 c' fl ∧
      c'.env = env0 ∧ c'.result = c.result ∧ c'.defers = c.defers ∧
      ∀ b, 0 < fl b → c'.mem b = c.mem b := by
  have hR := hI.noRefs hres
  obtain ⟨envC, hE, hN, hA⟩ := hI
  rw [henv] at hE
  obtain ⟨n, restE, hv, hrest, he⟩ := hE.cons_inv
  obtain ⟨old, hmold, hold⟩ := varOK_old hv
  have hle : ∀ y, (Cnt.one a y) + n y + restE y + fl y ≤ 1 := fun y => by
    have := hA.le y
    rw [he] at this
    simpa using this
  have hna : n a = 0 := by have := hle a; simp at this; omega
  have hstep := step_exitScope (sigs := sigs) c rest a old hmold
  refine ⟨((c.withMem (c.mem.erase (Cnt.one a + n))).withEnv env0), ?_, ?_, ?_, rfl, rfl, ?_⟩
  · refine Reaches.step hstep ?_
    have h1 := drop_old sigs hold hR (fun b => by have := hle b; omega)
      (Task.freeCell a :: Task.popEnv :: rest)
    refine Reaches.trans h1 ?_
    have h2 := erase_free_step sigs hR (Task.popEnv :: rest) a hmold n hna
    refine Reaches.trans h2 ?_
    refine Reaches.step ?_ (Reaches.refl _)
    rw [step_popEnv]
    simp [henv, Config.withEnv, Config.withMem, Config.withKs]
  · have hz : ∀ b, 0 < restE b ∨ 0 < fl b → (Cnt.one a + n) b = 0 := fun b hb => by
      have := hle b
      by_cases e : b = a
      · subst e; simp at this ⊢; omega
      · simp [e] at this ⊢; omega
    have hE' : EnvOK ((c.withMem (c.mem.erase (Cnt.one a + n))).withEnv env0).mem σ0 env0 restE :=
      hrest.frame (fun b hb => by
        simp [Mem.erase_apply, hz b (Or.inl hb)])
    refine ⟨restE, hE', ?_, ?_⟩
    · have := hN
      unfold NodupKeys at this ⊢
      simp only [List.map_cons, List.nodup_cons] at this
      exact this.2
    · have h0 : Acct c ((restE + fl) + (Cnt.one a + n)) :=
        hA.congr (by rw [he]; exact Cnt.ext fun y => by simp <;> omega)
      exact h0.erase (c' := (c.withMem (c.mem.erase (Cnt.one a + n))).withEnv env0) rfl rfl
  · simp
  · intro b hb
    have := hle b
    have h1 : (Cnt.one a + n) b = 0 := by
      by_cases e : b = a
      · subst e; simp at this ⊢; omega
      · simp [e] at this ⊢; omega
    simp [Config.withEnv, Config.withMem, Mem.erase_apply, h1]


theorem exit_scope (sigs : List Sig) (c : Config) (rest : List Task) (x : Var) (a : Addr)
    (info : VarInfo) (σ0 : AState) (env0 : List (Var × Addr)) (fl : Cnt)
    (hI : Inv ((x, info) :: σ0) c fl) (henv : c.env = (x, a) :: env0)
    (hres : (c.result.map Val.refs).getD [] = [])
    (hlin : (info.init = .avail ∨ info.init = .maybe) → info.ty.hasLinear = false) :
    ∃ c', Reaches sigs (c.withKs (Task.exitScope a :: rest)) (c'.withKs rest) ∧ Inv σ0 c' fl ∧
      c'.env = env0 ∧ c'.result = c.result ∧ c'.defers = c.defers ∧
      ∀ b, 0 < fl b → c'.mem b = c.mem b :=
  exit_scope_any sigs c rest x a info σ0 env0 fl hI henv hres

end MosaicCore
