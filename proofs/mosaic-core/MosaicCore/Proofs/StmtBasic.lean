import MosaicCore.Proofs.EvalFrag
import MosaicCore.Proofs.EnvJoin
import MosaicCore.Proofs.StmtInv

namespace MosaicCore

def Stmt.noBorrow : Stmt → Bool
  | .skip => true
  | .seq first second => first.noBorrow && second.noBorrow
  | .letIn _ init body => init.noBorrow && body.noBorrow
  | .assign _ value => value.noBorrow
  | .cond _ t e => t.noBorrow && e.noBorrow
  | .matchEnum _ _ t _ e => t.noBorrow && e.noBorrow
  | .tryEnum _ _ _ => false
  | .whileLoop _ _ => false
  | .deferIn _ _ => false
  | .errDeferIn _ _ => false
  | .repeatN _ body => body.noBorrow
  | .consume _ => true
  | .ret value => value.noBorrow

def RunSpec (sigs : List Sig) (σ σ' : AState) (s : Stmt) : Prop :=
  ∀ (c : Config) (rest : List Task) (fl : Cnt),
    Inv σ c fl → (c.result.map Val.refs).getD [] = [] →
    ∃ c', Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs rest) ∧ Inv σ' c' fl ∧
      c'.env = c.env ∧ c'.result = c.result ∧ c'.defers = c.defers ∧
      ∀ b, 0 < fl b → c'.mem b = c.mem b

theorem run_skip (sigs : List Sig) (σ : AState) : RunSpec sigs σ σ .skip := by
  intro c rest fl hI hr
  refine ⟨c, Reaches.single ?_, hI, rfl, rfl, rfl, fun _ _ => rfl⟩
  simp [step, stepStmt, Config.withKs]

theorem run_seq (sigs : List Sig) (σ σ1 σ2 : AState) (a b : Stmt) (ha : RunSpec sigs σ σ1 a)
    (hb : RunSpec sigs σ1 σ2 b) : RunSpec sigs σ σ2 (.seq a b) := by
  intro c rest fl hI hr
  obtain ⟨c1, hr1, hI1, he1, hres1, hde1, hfr1⟩ := ha c (Task.run b :: rest) fl hI hr
  obtain ⟨c2, hr2, hI2, he2, hres2, hde2, hfr2⟩ := hb c1 rest fl hI1 (by rw [hres1]; exact hr)
  refine ⟨c2, ?_, hI2, by rw [he2, he1], by rw [hres2, hres1], by rw [hde2, hde1], fun x hx => ?_⟩
  · refine Reaches.step (c1 := c.withKs (Task.run a :: Task.run b :: rest)) ?_ ?_
    · simp [step, stepStmt, Config.withKs]
    · exact Reaches.trans hr1 hr2
  · rw [hfr2 x hx, hfr1 x hx]

theorem run_repeat (sigs : List Sig) (live : List Var) (body : Stmt)
    (hbody : ∀ σ σ', checkStmt sigs σ (body.vars ++ live) body = .ok σ' → RunSpec sigs σ σ' body) :
    ∀ (n : Nat) (σ σ' : AState), checkStmt sigs σ live (.repeatN n body) = .ok σ' →
      RunSpec sigs σ σ' (.repeatN n body)
  | 0, σ, σ', h => by
    have := repeat_zero_inv h
    subst this
    intro c rest fl hI hr
    refine ⟨c, Reaches.single ?_, hI, rfl, rfl, rfl, fun _ _ => rfl⟩
    simp [step, stepStmt, Config.withKs]
  | n + 1, σ, σ', h => by
    obtain ⟨σ1, hb, hr⟩ := repeat_succ_inv h
    intro c rest fl hI hres
    obtain ⟨c1, hr1, hI1, he1, hres1, hde1, hfr1⟩ :=
      hbody σ σ1 hb c (Task.run (.repeatN n body) :: rest) fl hI hres
    obtain ⟨c2, hr2, hI2, he2, hres2, hde2, hfr2⟩ :=
      run_repeat sigs live body hbody n σ1 σ' hr c1 rest fl hI1 (by rw [hres1]; exact hres)
    refine ⟨c2, ?_, hI2, by rw [he2, he1], by rw [hres2, hres1], by rw [hde2, hde1], fun x hx => ?_⟩
    · refine Reaches.step (c1 := c.withKs (Task.run body :: Task.run (.repeatN n body) :: rest))
        ?_ ?_
      · simp [step, stepStmt, Config.withKs]
      · exact Reaches.trans hr1 hr2
    · rw [hfr2 x hx, hfr1 x hx]

end MosaicCore
