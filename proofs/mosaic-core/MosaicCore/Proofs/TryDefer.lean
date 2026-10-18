import MosaicCore.Proofs.TryRun

namespace MosaicCore

theorem step_defer (sigs : List Sig) (c : Config) (rest : List Task) (cleanup body : Stmt)
    (err : Bool) :
    step sigs (c.withKs (Task.run (if err then Stmt.errDeferIn cleanup body
      else Stmt.deferIn cleanup body) :: rest)) =
      some { c with
        defers := (err, cleanup) :: c.defers
        ks := Task.run body :: Task.endDefer err :: rest } := by
  cases err <;> simp [step, stepStmt, Config.withKs]

theorem step_endDefer (sigs : List Sig) (c : Config) (rest : List Task) (err : Bool)
    (cleanup : Stmt) (tail : List (Bool × Stmt))
    (h : c.defers = (err, cleanup) :: tail) :
    step sigs (c.withKs (Task.endDefer err :: rest)) =
      some { c with defers := tail, ks := if err then rest else Task.run cleanup :: rest } := by
  simp [step, Config.withKs, h]

theorem run_defer_flag (sigs : List Sig) (σ : AState) (live : List Var) (cleanup body : Stmt)
    (err : Bool) (hokClean : cleanup.cleanupOK = true) (hbTry : body.tryOK sigs = true)
    (hbdy : checkStmt sigs σ live body = .ok σ)
    (hclean : checkStmt sigs σ live cleanup = .ok σ)
    (hbody : RunSpecT sigs σ σ body) :
    RunSpecT sigs σ σ (if err then Stmt.errDeferIn cleanup body else Stmt.deferIn cleanup body) := by
  have hClean : CleanOK σ cleanup := CleanOK.of_check sigs cleanup σ σ live hokClean hclean
  have hap : cleanup.applyClean σ = σ := applyClean_eq_check sigs cleanup σ σ live hokClean hclean
  intro c rest hI hres hnone hDef
  let c1 : Config := { c with
    defers := (err, cleanup) :: c.defers
    ks := Task.run body :: Task.endDefer err :: rest }
  have hstep : step sigs (c.withKs (Task.run (if err then Stmt.errDeferIn cleanup body
      else Stmt.deferIn cleanup body) :: rest)) = some c1 := step_defer sigs c rest cleanup body err
  have hI1 : Inv σ c1 0 := Inv.withParts hI rfl rfl rfl
  have hDef1 : DefersInv σ c1.defers := hDef.cons hClean
  have hres1 : (c1.result.map Val.refs).getD [] = [] := hres
  have hnone1 : c1.result = none := hnone
  rcases hbody c1 (Task.endDefer err :: rest) hI1 hres1 hnone1 hDef1 with
    ⟨c3, hr3, hI3, he3, hres3, hde3, hD3⟩ |
    ⟨cR, hrR, hIR, heR, hdeR, hksR, v, tt, hresR, hownR⟩
  · have hdef3 : c3.defers = (err, cleanup) :: c.defers := by
      rw [hde3]
    have hDtail : DefersInv σ c.defers := by
      intro e he
      apply hD3 e
      rw [hdef3]
      exact List.mem_cons_of_mem _ he
    let c4base : Config := { c3 with defers := c.defers }
    have hend := step_endDefer sigs c3 rest err cleanup c.defers hdef3
    have hI4base : Inv σ c4base 0 := Inv.withParts hI3 rfl rfl rfl
    have hres4base : c4base.result = none := hres3
    have hres4nil : (c4base.result.map Val.refs).getD [] = [] := by
      rw [hres4base]
      rfl
    cases err with
    | false =>
      have hend' : step sigs (c3.withKs (Task.endDefer false :: rest)) =
          some (c4base.withKs (Task.run cleanup :: rest)) := by
        simpa [c4base, Config.withKs] using hend
      obtain ⟨c5, hr5, hI5, he5, hres5, hde5⟩ :=
        run_cleanup sigs cleanup σ hClean c4base rest hI4base hres4nil
      rw [hap] at hI5
      refine Or.inl ⟨c5, Reaches.step hstep (Reaches.trans hr3 (Reaches.step hend' hr5)),
        hI5, by rw [he5, he3], by rw [hres5]; exact hres3, ?_, ?_⟩
      · rw [hde5]
      · rw [hde5]
        exact hDtail
    | true =>
      have hend' : step sigs (c3.withKs (Task.endDefer true :: rest)) =
          some (c4base.withKs rest) := by
        simpa [c4base, Config.withKs] using hend
      refine Or.inl ⟨c4base, Reaches.step hstep (Reaches.trans hr3 (Reaches.single hend')),
        hI4base, by rw [he3], hres4base, rfl, hDtail⟩
  · exact Or.inr ⟨cR, Reaches.step hstep hrR, hIR, heR, hdeR, hksR, v, tt, hresR, hownR⟩

theorem run_try (sigs : List Sig) :
    ∀ (s : Stmt) (σ : AState) (live : List Var) (σ' : AState),
      checkStmt sigs σ live s = .ok σ' → s.tryOK sigs = true →
      RunSpecT sigs σ σ' s
  | .tryEnum x okVar body, σ, live, σ', h, hb => by
    simp only [Stmt.tryOK] at hb
    obtain ⟨i, okTy, errTy, σb, hxi, hity, hinit, hcopy, hokNone, hAll, hcb, hex⟩ :=
      tryEnum_inv h
    exact run_try_enum sigs σ σ' live x okVar body i okTy errTy σb hxi hity hinit
      hcopy hokNone hAll hcb hex (run_try sigs body _ live σb hcb hb)
  | .deferIn cleanup body, σ, live, σ', h, hb => by
    have hb' : cleanup.cleanupOK = true ∧ body.tryOK sigs = true := by
      simpa [Stmt.tryOK, Bool.and_eq_true] using hb
    obtain ⟨σ1, σ2, hbdy, hbeq, hclean, hceq, hσ2⟩ := deferIn_inv h
    have he1 : σ1 = σ := of_decide_eq_true hbeq
    have he2 : σ2 = σ1 := of_decide_eq_true hceq
    have hbdy' : checkStmt sigs σ live body = .ok σ := by
      rw [he1] at hbdy
      exact hbdy
    have hclean1 : checkStmt sigs σ live cleanup = .ok σ2 := by
      rw [he1] at hclean
      exact hclean
    have hclean' : checkStmt sigs σ live cleanup = .ok σ := by
      rw [he2, he1] at hclean1
      exact hclean1
    have hσeq : σ' = σ := by rw [hσ2, he2, he1]
    have hRun := run_defer_flag sigs σ live cleanup body false hb'.1 hb'.2 hbdy' hclean'
      (run_try sigs body σ live σ hbdy' hb'.2)
    simpa [hσeq] using hRun
  | .errDeferIn cleanup body, σ, live, σ', h, hb => by
    have hb' : cleanup.cleanupOK = true ∧ body.tryOK sigs = true := by
      simpa [Stmt.tryOK, Bool.and_eq_true] using hb
    obtain ⟨σ1, σ2, hbdy, hbeq, hclean, hceq, hσ2⟩ := errDeferIn_inv h
    have he1 : σ1 = σ := of_decide_eq_true hbeq
    have he2 : σ2 = σ1 := of_decide_eq_true hceq
    have hbdy' : checkStmt sigs σ live body = .ok σ := by
      rw [he1] at hbdy
      exact hbdy
    have hclean1 : checkStmt sigs σ live cleanup = .ok σ2 := by
      rw [he1] at hclean
      exact hclean
    have hclean' : checkStmt sigs σ live cleanup = .ok σ := by
      rw [he2, he1] at hclean1
      exact hclean1
    have hσeq : σ' = σ := by rw [hσ2, he2, he1]
    have hRun := run_defer_flag sigs σ live cleanup body true hb'.1 hb'.2 hbdy' hclean'
      (run_try sigs body σ live σ hbdy' hb'.2)
    simpa [hσeq] using hRun
  | .seq a b, σ, live, σ', h, hb => by
    obtain ⟨σ1, h1, h2⟩ := seq_inv h
    simp only [Stmt.tryOK, Bool.and_eq_true] at hb
    exact run_seq_t sigs σ σ1 σ' a b
      (run_try sigs a σ _ σ1 h1 hb.1) (run_try sigs b σ1 live σ' h2 hb.2)
  | .letIn x init body, σ, live, σ', h, hb => by
    obtain ⟨hnoneX, t, ht, σ1, hbc, hexit⟩ := letIn_inv h
    have hb' : init.noBorrow = true ∧ body.tryOK sigs = true := by
      simpa [Stmt.tryOK, Bool.and_eq_true] using hb
    exact run_letIn_t sigs σ σ' live x init body hb'.1 hnoneX t ht σ1 hbc hexit
      (run_try sigs body _ live σ1 hbc hb'.2)
  | .skip, σ, live, σ', h, hb => run_plain_t sigs .skip σ live σ' h (by simpa [Stmt.tryOK] using hb)
  | .assign target value, σ, live, σ', h, hb =>
    run_plain_t sigs (.assign target value) σ live σ' h (by simpa [Stmt.tryOK] using hb)
  | .cond test t e, σ, live, σ', h, hb =>
    run_plain_t sigs (.cond test t e) σ live σ' h (by simpa [Stmt.tryOK] using hb)
  | .matchEnum x y lt z rt, σ, live, σ', h, hb =>
    run_plain_t sigs (.matchEnum x y lt z rt) σ live σ' h (by simpa [Stmt.tryOK] using hb)
  | .whileLoop test body, _, _, _, _, hb => by simp [Stmt.tryOK, Stmt.noBorrow] at hb
  | .repeatN n body, σ, live, σ', h, hb =>
    run_plain_t sigs (.repeatN n body) σ live σ' h (by simpa [Stmt.tryOK] using hb)
  | .consume target, σ, live, σ', h, hb =>
    run_plain_t sigs (.consume target) σ live σ' h (by simpa [Stmt.tryOK] using hb)
  | .ret value, σ, live, σ', h, hb =>
    run_plain_t sigs (.ret value) σ live σ' h (by simpa [Stmt.tryOK] using hb)

end MosaicCore
